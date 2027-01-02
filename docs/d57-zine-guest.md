# D57: ZINE's guest mode, AmigaOS window programs on the Zenix desktop (design note)

Status: **approved, building** (the partner 2026-12-06, docs/decisions.md "Five approvals" item 2; the questions of
section 11 answered 2026-11-17, decisions.md "The order to 1.0, and D57"). Revision 2 (2026-12-07) brings the study up
to today's main (`3d5c0ac`: D60 full protection through stage 7/D69, D65 native RTG, D66 UI scaling, D68 the debugger
on demand) and fixes the plan for the first milestone, steps 0 and (a) of section 9: **section 12 is the plan being
built and wins where the older sections differ**; section 13 is step (b)'s plan (2026-12-07), section 14 step (c)'s, section 15 step (d)'s, section 16 step (e)'s first part, section 19 the console windows, section 20 step (f), custom screens (`CON:`, `RAW:`; 15.8's design replaced by 18.4 and 19), section 22 music players (interrupts, the sound chip). Revision 1 was a design study written 2026-11-17 for the partner's
dream of that day: "Installing and running an Amiga gui program on the desktop using zine is the dream ... Kinda how
wine does it in Linux." Facts about Zenix are *read* from main; facts about AmigaOS come from the public autodocs and
manuals (knowledge base `manuals/`), the NDK 3.2's interface files (names and numbers only), the knowledge base's
AmigaOS 3.1 study notes (aos31-study/, ideas only), and Wine's public design documents (ideas only). No AmigaOS source
was read for this. Marks: *read*, *verified*, *proposed*, as in D29.

## 1. In plain words

- **Today ZINE takes over the machine** (D29): Zenix pauses, the program gets the chips, the interrupts and nearly all
  memory, and Zenix comes back when it ends. That is right for demos and games, and it stays exactly as it is.
- **Guest mode is the second way**, the Wine way: the Amiga program runs **inside an ordinary Zenix process**, next to
  the shell, the file view and the other programs. Its windows are desktop windows that zdesk moves, raises and
  minimises like any other; its menus are in the desktop's bar; its files are Zenix files; it can be closed from the
  desktop. Nothing of Zenix pauses.
- **Simpler than Wine in one big way:** Wine has to stand in for Windows on the same CPU but a different OS; we are
  on the same CPU *and* the programs were written for an OS whose interfaces are documented function by function
  (the autodocs). No CPU emulation, no translation of code: the program's 68k code runs at full speed, and every
  library call is a `jsr` into our own code in the same process.
- **What it is not:** a way to run demos and hardware-banging games on the desktop (they keep take-over mode), or an
  AmigaOS inside Zenix (we never boot or ship AmigaOS code; the user's own copies of closed libraries, such as MUI,
  are run, never shipped).
- **The verdict of this study:** feasible, and much of it already exists in ZINE's library code. Roughly 140-200 of
  the helper's hours for steps (a) to (e) of section 9, about three small kernel changes, and one new displayd
  request. The first milestone (a hello-world Intuition window with text and a close gadget, on the desktop) is about
  25-30 hours including the groundwork.

## 2. What exists, and what others did (checked first)

### 2.1 In Zenix (*read*)

- **ZINE's small AmigaOS** (`user/zine/`, about 490 KB of source; the blob's code about 117 KB): exec (memory with
  MemHeaders and pools, lists, ports, signals, semaphores, tasks with switching since 16.16, libraries with
  `LoadSeg`/`InitResident` of a program's own disk libraries since 16.8), dos (a volume, assigns in `zpath.c`, names
  without case, packets, `Execute`, `CreateNewProc`), graphics (RastPort drawing by the CPU into a BitMap: `Text`,
  `RectFill`, `SetRast`, `Move`, pens and draw modes since 16.12; fonts and `diskfont.library` through the desktop's
  `amifont` reader since 16.13), intuition (screens in depth order, windows as structures, IDCMP from input since 16.17),
  gadtools (structures and messages, no drawing), keymap, console/input/keyboard/gameport/timer/audio devices,
  lowlevel, and the hunk loader with overlays. All of it runs **in supervisor mode with the machine taken over**; most
  of the library logic is plain C that does not care.
- **The desktop** (D38): displayd draws everything; programs send batches of drawing orders (`DPY_DRAW`), register
  planar images (`DPY_IMAGE`, depth 1-4, "the server keeps a copy"), get events in a ring (`EV_KEY`, `EV_BUTTON`,
  `EV_MOTION`, `EV_RESIZE`, `EV_EXPOSE`, `EV_FOCUS`, `EV_CLOSE`, `EV_MENU`); a window's menus go to zdesk's bar with
  `DPY_MENU` (a text of at most 512 bytes, "Title\tItem\tItem\n..."); window kinds `WK_NORMAL`, `WK_DIALOG`, `WK_BAR`,
  `WK_DESKTOP` (display/proto.h). Amiga bitmap fonts (amifont, D38 "Fonts"), TrueType drawn into Amiga bitmap fonts
  (D51).
- **Screens of a program's own** (D55, `DPY_SCREEN`): a mode, a palette and planes in the program's own chip RAM it
  draws into directly, a checked Copper list in Zenix's own form, front and back with Left Amiga+N, planes held by the
  kernel while shown (`CON_HOLD`). Exactly the shape of an AmigaOS custom screen.
- **Processes** (architecture.md 6, limits.md): one address space, `nproc` process slots (32 or 64), up to `NREG` 16 memory regions a
  process, **no threads**, the kernel never preempted, user processes preempted. Signals with handlers through one
  entry point (D16), `alarm`, `poll`/`evwait` on event bits. The kernel saves **no FPU state** (Zenix is
  `-msoft-float`; nothing in `kernel/` saves FP registers).
- **Memory protection** (D41, optional, 68030/040/060 with an MMU): identity mapped, one tree; a protected process
  sees only its own blocks; page 0 (address 4 included), the ROM and the custom chips are not its own; a fault ends
  only that process (status 139). *Revision 2:* since D60 (stages 0-7, D69) every process, the servers included, has
  a tree of its own, buffers are lent to servers only for the time of a request, and the display server's blitter and
  Copper are checked by the kernel against its own chip RAM (section 12.1).
- **Archives** (D33): LhA and LZX unpacking; packages (D22, zpkg).

### 2.2 Elsewhere (searched 2026-11-17)

| Project | What it does | Licence | What we take |
|---|---|---|---|
| **vamos** (amitools, Christian Vogelgsang; [lallafa.de](https://lallafa.de/blog/amiga-projects/amitools/vamos), github.com/cnvogelg/amitools) | "the virtual AmigaOS runtime (aka Wine for Amiga)": runs AmigaOS **CLI** programs on Linux/macOS with a 68k emulator (Musashi), exec and dos replaced by Python, paths mapped to host folders, volumes and assigns configured per user | GPL-2.0 | The proof that exec + dos stand-ins carry real programs (compilers, LhA, xvs.library: knowledge base amiga/xvs-virus-scanning-on-linux.md, *verified* there); its config idea (volumes, assigns, a "prefix" in a config file). No GUI at all. Ideas only; we need no code (different language, emulated CPU). |
| **Janus-UAE** (sourceforge janus-uae, GPL-2.0) and AmiBridge | a UAE whose AmigaOS windows appear as host (AROS) windows ("coherency"/rootless mode) | GPL-2.0 | The look of the goal; but it runs the real Kickstart and Workbench in an emulated machine and patches Intuition from inside, the opposite of our approach. Lesson: per-window integration needs window-level hooks, which we have natively. |
| **Emumiga** (AROS) | runs 68k AmigaOS programs on x86 AROS by emulating the CPU and calling AROS's native libraries | not found | Same idea as ours on another CPU; confirms the library-level approach. |
| **AROS m68k** | an open AmigaOS 3.1 work-alike: "system friendly" 68k binaries run on it | AROS Public License | A reference for behaviour only. Not a base (the partner's view, and it is a whole OS, not a guest runtime). |
| **MorphOS ABox/Trance, AmigaOS 4 Petunia** | 68k programs inside a PPC AmigaOS, the 68k calls routed to native libraries | closed | Ideas: the "library jump table points at native code" trick is what we do too. |
| **Wine** (winehq.org design documents) | Windows programs on Linux | LGPL | Ideas, below. |

**Ideas taken from Wine's design** (*read*: its public architecture and configuration documents):
1. **The prefix**: a folder holding a whole pretend system (`drive_c`, the registry), so programs install and break
   things there and nowhere else. Here: section 5.2.
2. **Built-in versus native libraries** (Wine's "DLL overrides"): each library is either Wine's own or the real one
   from disk, chosen per library and per program. Here: section 6.
3. **Managed and unmanaged windows**, and the **virtual desktop** fallback (all of a program's windows inside one
   host window when it misbehaves with the window manager). Here: sections 4.1 and 4.7.
4. **wineserver**: one small process holding what Windows programs share (named objects, messages between
   programs). Here: section 3.5, later.
5. **Separate projects installed on demand** (wine-mono, wine-gecko): here OpenMUI as the MUI provider (section 6.3).

## 3. The model: a guest process

### 3.1 The shape

`zine -g PROGRAM` (and, from the desktop, double-clicking an Amiga program or its icon) starts **one Zenix process
per Amiga program**, the guest. In its own memory it holds:

- **The guest runtime**: ZINE's library code built a second time, for user mode, without the hardware parts (section
  3.3). *Revision 2:* a ZEXE program like every command (ZEX2's shared code is used only by test programs today), so a
  second guest pays for the code again (12.2).
- **Its own ExecBase and library bases**, with jump tables pointing into the runtime. Every library call is a `jsr
  -LVO(a6)` that lands in a small assembler stub (`blobs.S`'s are the model): it saves the program's `a5`, loads the
  runtime's own data base (Zenix's pure programs keep it in `a5`, D13) from a private field of the library base, calls
  the C function with the registers the autodoc names, and puts `a5` back. No trap, no system call: a library call
  costs what it costs on AmigaOS.
- **The program**, loaded by ZINE's hunk loader (overlays too) into memory from the runtime's allocator.
- **Its windows' canvases** (section 4.1) in chip RAM where there is room.

**What changes against take-over mode:**

| | Take-over (D29, today) | Guest (this note) |
|---|---|---|
| Zenix | paused, its state checksummed | runs on, untouched |
| CPU mode of the library code | supervisor | user |
| Who may run it | root and the `zine` group, at the console | any user with a desktop session (or a terminal for CLI programs) |
| The chips, interrupts, vectors | the program's | Zenix's; the program never touches them |
| `Forbid`/`Disable` | stop everything | stop only the guest's own task switching and its pretend interrupts (3.2) |
| Memory | nearly all chip, all free fast | what the guest asks Zenix for, like any process |
| Display | the program's own Copper lists | desktop windows (or a D55 screen) |
| Files | an in-memory copy of the program's folder, writes gone afterwards | real Zenix files through the prefix (5), writes kept |
| A crash | a cold start into Zenix, the disks safe | the guest ends; with D41 nothing else is touched (7) |

### 3.2 Tasks, signals and ports in one process

Zenix has no threads, and needs none here: **exec's tasks become the guest runtime's own coroutines inside the one
process**, exactly the bookkeeping 16.16 already built (the ready and waiting lists, `tc_SPReg`, `TS_*`, priorities,
the quantum), with the switch done in user mode (save the registers on the task's stack, load the next one's; the
supervisor trick of 16.16 is not needed, because nothing preempts the runtime's own code except a Zenix signal, which
it holds off while it changes the lists).

- **Waiting:** when every guest task waits (`Wait`, `WaitPort`, `WaitIO`, `Delay`, `WaitTOF`), the runtime calls
  `evwait` (D16) on what can wake one: the display's event bit (input for its windows), a timeout (the earliest
  `timer.device` request or `Delay`), the vertical blank (`CON_VBLANK`, D55) when a task waits in `WaitTOF` or a
  `VERTB` server is installed. So an idle Amiga program costs nothing, as on AmigaOS.
- **Preemption** between the guest's own tasks: at first only at those waits (cooperative), which is enough for
  programs with one task and for the common "main task plus a helper that waits" pattern. Later, if a program needs
  it, a D16 `alarm` whose handler switches tasks when the interrupted code is the program's, never the runtime's
  (built 2026-12-29: 23.46). Between the guest and other Zenix programs Zenix's own scheduler preempts as for
  any process.
- **Pretend interrupts:** `AddIntServer(INTB_VERTB)` servers and soft interrupts (`Cause`, `PA_SOFTINT` ports) are
  called by the runtime at its switch points and after each vertical blank it waited for, with "interrupt" state
  (`Disable` holds them off: it is a counter in the runtime, nothing more). Other levels (`AddIntServer` on PORTS,
  EXTER, the audio channels; `SetIntVector`) answer as on a system with the slot taken: the program's own error path,
  or the "wants the whole machine" message (3.4).
- **Signals and messages** are exec's own (AllocSignal, Signal, PutMsg, ReplyMsg), inside the process: no Zenix
  message per Amiga message.
- **Input is pumped at switch points**: the runtime reads the display's event ring when a task waits, and also in
  `GetMsg` on a window's port (programs that poll without waiting). A program that computes for seconds without asking
  gets its clicks when it next asks; zdesk still moves and raises its windows meanwhile (displayd does that, 4.1). This
  is the one visible difference from AmigaOS, where Intuition runs in input.device's task (aos31-study/
  intuition-and-console.md: "Intuition has no task", a state machine fed by input.device, *read*). The same state
  machine idea fits the runtime: one function fed events, called at switch points.

### 3.3 Reusing ZINE's code

The blob mixes three kinds of code: (1) **pure library logic** (lists, memory headers, tasks, dos names and assigns,
the hunk loader, RastPort drawing into a BitMap, fonts, gadtools structures, keymap); (2) **hardware** (Copper lists,
`LoadView`, the CIA resources, interrupts, the blitter, audio.device's DMA, input from the chips); (3) **the session**
(memory evacuation, checksums, the ways back). Guest mode links (1) with a new (2') of desktop calls and none of (3).
The split is mostly by file already (`blibs.c`, `bmore.c`, `btask.c`, `bgad.c`, `bfont.c` against `blob.c`,
`binput.c`, the `.S` files); where a function mixes, it calls a small `zhw_*` interface with two builds. **One source,
two builds**, so a fix in a library function helps demos and window programs alike. The cost is discipline: every new
take-over function must keep the line.

### 3.4 What breaks the model

- **Programs that touch the hardware** (`$DFF000`, the CIAs, `OwnBlitter` and then the blitter's registers, their own
  interrupt vectors, `LoadView` of their own View, `Supervisor` for anything but reading the VBR or the cache
  registers). With D41 on, the first touch faults and the guest ends with a line the runtime turns into "NAME touches
  the custom chips: run it with zine -t (the whole machine)". **Without an MMU** (the stock A1200, a PiStorm with an
  Emu68 that has none; ours has one since 2026-12, D130) nothing can stop the touch: a poked colour register flickers the desktop, a poked `DMACON` can blank it. The runtime
  catches what goes through libraries (`OwnBlitter`, `LoadView`, `SetIntVector`, `AddICRVector`, `Disable` followed
  by a busy loop is invisible) and stops with the same message; the rest is the no-MMU limit as everywhere in Zenix
  (D8). A list of known take-over programs (`/etc/zine/takeover`, by name and size) can choose the mode before the
  first instruction.
- **Forbid-heavy code**: `Forbid` only stops the guest's own tasks, which is what the program means by it (no other
  Amiga task runs in between). A program that uses `Forbid` to protect a *system* list it walks (`SysBase->TaskReady`,
  the port list) sees the guest's own lists, consistent. A program that spins on a variable set by another program's
  task (a different guest) waits for ever: guests do not share memory (3.5).
- **Poking other tasks' memory or the system's structures:** inside the guest it works (it is all the guest's); across
  guests it does not, by design. Programs that patch the OS (`SetFunction` on intuition or dos to change every
  program's behaviour: commodities like "MagicMenu", Workbench enhancers) only change their own guest: harmless and
  useless. Monitors that list "all tasks" see their own guest.
- **Address 4.** Every Amiga program reads `ExecBase` with `move.l 4.w,a6`. Zenix has one address space, so address
  4 is shared by every process. **Kernel change K1** (section 8): a guest process carries the longword it wants at
  address 4, and the context switch writes it there when it switches *to* a guest (one compare and one store; a
  non-guest switch costs one compare). Without an MMU the program reads its own ExecBase; with D41 page 0 (`0`-`0xFFF`:
  the vectors' old place, unused since VBR moved, and the copier at `0x500`) becomes readable, read only, for guest
  processes (a write to it faults, as one should). The guest's ExecBase has a deliberately wrong `ChkBase`, so a reset
  during a guest's turn never believes it (D29 2.2: the ROM checks that sum) and Zenix's reset path is unchanged.
- **Privileged and missing instructions.** A user-mode `move sr,dx` (68010+), `movec`, `Supervisor()`, the 68040/060's
  missing FPU and integer instructions (ZINE's `zsp040.S`/`zsp060.S` stand in for them in supervisor mode today):
  in a Zenix process each one is a fault and the process is killed (D16: faults have no handlers). **Kernel change K2**:
  for a guest, the privilege violation, line-A, line-F, illegal-instruction and the FPU's unimplemented-instruction
  vectors are delivered to the guest's own handler (D16's one entry point, with the frame) instead of killing it; the
  runtime emulates `Supervisor()` for the few things programs do with it (read VBR: 0; cache registers: through
  Zenix's cache flush), `move sr` (the user byte and S clear), and reuses the 040/060 stand-in code in user mode.
- **The FPU.** Programs built for a 68881/2 (and the math libraries on an FPU machine) keep live values in FP
  registers across a Zenix context switch. One guest alone is safe (no Zenix program touches the FPU), two are not.
  **Kernel change K3**: processes marked as FPU users (every guest, on a machine with an FPU) have their FPU state
  saved and restored by the switch (`fsave`; if not a null frame, `fmovem` of the eight registers and the control
  registers; 16.16's per-task code shows the shape), lazily: only when the previous FPU user was another process.
- **Stacks:** the guest's tasks run on stacks in its own regions, not in the stack block Zenix gave the process. D16's
  signal delivery checks the stack pointer against the process's stack (512 bytes above the guard); for a guest it
  must accept any of the process's own regions (part of K2).

### 3.5 One process per program, or one for all?

**Proposed default: one process per program.** Programs sit side by side, a crash ends one (with D41), memory is
freed when it ends, and K1's address-4 switch makes each one's ExecBase its own. What it gives up: Amiga programs
talking to each other (an ARexx port another program finds with `FindPort`, a public screen another program opens
on, the clipboard through `clipboard.device`, AppWindows dropped on from Workbench). Those are later and come through
**a small broker** (Wine's wineserver idea): `zguestd`, a Zenix server that holds the names of public ports and
screens and passes messages between guests by copying them (an ARexx message is a small structure and strings), and
the clipboard as the desktop's own clipboard (D38 "later"). The alternative, all Amiga programs as tasks of one shared
guest (AmigaOS's own model: one ExecBase, one memory), makes sharing free but ties every Amiga program's fate to the
worst one, and is a question for the partner (11).

## 4. Graphics, layers and Intuition on top of displayd

### 4.1 A window is a desktop window with a canvas

- **`OpenWindow`/`OpenWindowTagList` on a public screen** (the Workbench screen, `LockPubScreen(NULL)`, or no screen
  named) opens a desktop window (`DPY_WIN_NEW`, `WK_NORMAL`; requesters and `WFLG_BORDERLESS` pop-ups `WK_DIALOG`) of
  the Amiga window's size, and gives the program a real `struct Window` with its `RPort`, `UserPort`, `BorderLeft/Top/
  Right/Bottom`, `MouseX/Y`, `IFont`.
- **The canvas:** the window's RastPort draws into a **planar BitMap of the window's own** (the desktop's depth: 4
  planes on AGA, 3 on OCS/ECS), allocated by the guest. All of graphics' drawing is done by the CPU into it (ZINE's
  `Text`, `RectFill` and friends are already that code), then the changed rectangles are shown. The canvas holds
  everything the window shows, so for the program **every window is effectively smart refresh**: raising, moving or
  uncovering it never asks the program to draw again (Intuition's smart refresh, which D38 already chose for the
  desktop). `WFLG_SIMPLE_REFRESH` windows simply get fewer `IDCMP_REFRESHWINDOW` messages: one after a resize (the new
  area) and none for being uncovered. `WFLG_SUPER_BITMAP` is the same thing with the program's own BitMap.
- *Revision 2: D69's checked blitter reaches only the display server's own chip RAM, so the canvas is copied at the
  request instead of blitted in place; the canvas lives in the guest's fast RAM (12.5). The paragraph below is the
  study's first idea.*
- **New displayd request, `DPY_CANVAS`** (D1-style: the client's memory read in place): "this window's inside is this
  planar bitmap in my chip RAM; these rectangles changed". displayd blits the changed rectangles onto the screen,
  clipped to what is visible, with the blitter, and for a window whose canvas is complete it need not keep hidden
  pieces of its own (saving the chip RAM D38 6 budgets). The planes are held by the kernel while shown, as D55's
  screens' planes are (`CON_HOLD`), so a guest that dies cannot free them under the blitter. On a machine short of
  chip RAM the canvas lives in fast RAM and displayd copies it by the CPU (the console's speed). The existing
  `DPY_IMAGE` ("the server keeps a copy") would cost a copy per change: not used for windows.
- **When to show:** the runtime collects changed rectangles and sends one `DPY_CANVAS` at each switch point (a wait, a
  `GetMsg`), and at most every frame while a program draws without waiting (from the vertical-blank pump), so a
  program that draws a hundred lines then waits costs one request.
- **Frames: the program's own Amiga border, by default.** Intuition programs place gadgets in and around their borders
  (`GZZ` windows, border gadgets, `BorderTop` from the screen's font) and expect the depth, zoom, drag and size
  gadgets where Intuition puts them. The runtime draws the classic frame into the canvas (the pens of 4.4), and the
  desktop window is undecorated (a new window kind, `WK_GUEST`: no frame of zdesk's, but zdesk still places it,
  minimises it and lists it in the bar). A press on the drag bar asks displayd to drag (`DPY_WM_DRAG`-like, through
  zdesk); the depth gadget raises or lowers through zdesk; the close gadget sends `IDCMP_CLOSEWINDOW` (the program
  decides, as `EV_CLOSE` already works). **The other choice**, zdesk's frame around a borderless Amiga window (Wine's
  "let the window manager decorate"), makes Amiga windows look like every other desktop window but breaks border
  gadgets; a per-program setting, and a question for the partner (11).

### 4.2 Layers inside a canvas

Because every window has its own canvas, **no other window ever overlaps it inside the canvas**: overlapping windows
are displayd's business. That shrinks layers.library to what one window needs: a layer for the window (two for a
`GZZ` window: the border and the inside), the program's clip regions (`InstallClipRegion`, used by listviews, MUI and
many 3.x programs), requesters' layers inside the window (`Request`), `BeginRefresh`/`EndRefresh` with the window's
damage, `LockLayer`/`LockLayerInfo` as counters (only the guest's tasks contend), `ScrollRaster` and `ClipBlit` inside
the canvas. Real overlapping layers are needed only for custom screens (4.5).

### 4.3 IDCMP from the desktop's events

| displayd event | Intuition message |
|---|---|
| `EV_KEY` | `IDCMP_RAWKEY` (the raw code and qualifiers), or `IDCMP_VANILLAKEY` for a key-down that gives one character (the desktop's keymap, so the Swedish keys come out right); ZINE's 16.17 code makes both, with the previous keys in `im_IAddress` for dead keys |
| `EV_BUTTON` | `IDCMP_MOUSEBUTTONS` (`SELECTDOWN`/`UP`, `MENUDOWN`/`UP` with `WFLG_RMBTRAP`), or the runtime's own gadget handling: `IDCMP_GADGETDOWN`/`GADGETUP`, the system gadgets |
| `EV_MOTION` | `IDCMP_MOUSEMOVE` with `WFLG_REPORTMOUSE` (the window asks displayd for motion only then); at most 5 unreplied, as Intuition (aos31-study, *read*) |
| `EV_RESIZE` | `IDCMP_NEWSIZE` (and `IDCMP_CHANGEWINDOW`), the canvas reallocated with its old content kept, `IDCMP_REFRESHWINDOW` for the new part |
| `EV_FOCUS` | `IDCMP_ACTIVEWINDOW`/`INACTIVEWINDOW`, `WFLG_WINDOWACTIVE`, the frame redrawn active or inactive |
| `EV_CLOSE` (zdesk's close) | `IDCMP_CLOSEWINDOW` |
| `EV_MENU` | `IDCMP_MENUPICK` with the `FULLMENUNUM` of the item |
| the runtime's 10 Hz tick | `IDCMP_INTUITICKS` (only after the last one was replied) |

`keymap.library`'s `MapRawKey`/`MapANSI` need an Amiga `KeyMap` for the desktop's layout: the runtime builds it from
Zenix's own `sv`/`us` tables (we write them; AmigaOS's keymap files are not ours to ship).

### 4.4 Screens, pens and fonts

- **The public screen is the desktop.** `LockPubScreen(NULL)`/`"Workbench"` gives a `struct Screen` of the desktop's
  size, depth and font (the desktop's UI font through amifont; Topaz 8 the fallback), with a `DrawInfo` whose pens
  (`DETAILPEN`, `BLOCKPEN`, `TEXTPEN`, `SHINEPEN`, `SHADOWPEN`, `FILLPEN`, `FILLTEXTPEN`, `BACKGROUNDPEN`,
  `HIGHLIGHTTEXTPEN`, the bar pens) are the desktop look's colour numbers. Its own `RastPort` draws into nothing (an
  empty clip): programs that draw straight onto the Workbench screen lose that drawing, harmlessly.
- **Colours:** the desktop has 16 colours on AGA and 8 on OCS/ECS, set by the look. `ObtainBestPen`/`FindColor` give
  the nearest of them; `ObtainPen` with `PEN_EXCLUSIVE` and `SetRGB4`/`LoadRGB32` on the Workbench's ViewPort are
  refused or ignored, as on a full Workbench screen, and programs fall back. Old programs that assume pens 0-3 are the
  Workbench 2.x grey, black, white and blue look right only if the look's first four colours are close to those: a
  question for the partner (11).
- **Fonts:** `OpenFont`/`OpenDiskFont` read `FONTS:` (the prefix's fonts plus the desktop's font folder, a
  multi-directory assign), with ZINE's `bfont.c` and the desktop's amifont reader; D51's TrueType fonts are Amiga bitmap
  fonts too, so they come free. Text is drawn by the guest into its canvas, so the guest's fonts never need displayd.

### 4.5 Custom screens

`OpenScreen` with the program's own mode and palette becomes a **D55 screen** (`DPY_SCREEN`): planes in the guest's
chip RAM, `SetRGB*`/`LoadRGB*` as `SS_PALETTE`, double buffering (`ChangeScreenBuffer`, `ChangeVPBitMap`) as
`SS_PLANES`, Left Amiga+N and the program's `ScreenToFront`/`Back` as `SS_FRONT`, keys and the mouse as `EV_*` with
`win` 0. On a custom screen there is no desktop: the runtime's Intuition draws the screen's title bar, its windows,
their frames and the menus itself into the screen's planes, and windows on it **overlap**, so this needs real layers
(smart refresh's hidden pieces, simple refresh's damage). That is the larger half of layers.library, and it comes
after the public-screen steps (9, step f). Copper effects through `UCopList` map onto D55's checked instructions
where they are waits, colours and plane pointers.

### 4.6 Gadgets, menus, requesters

- **Intuition's own gadgets** (boolean, string with editing and `IDCMP` on Return, proportional with the knob), the
  system gadgets, `RefreshGList`, `AddGList`, `ActivateGadget`, drawn into the canvas in the classic look from the
  `DrawInfo` pens; hit-tested by the runtime from button events.
- **GadTools** (ZINE has the structures; guest mode adds the drawing and the behaviour): `BUTTON`, `CHECKBOX`,
  `INTEGER`, `LISTVIEW`, `MX`, `CYCLE`, `NUMBER`, `PALETTE`, `SCROLLER`, `SLIDER`, `STRING`, `TEXT`; `GT_SetGadgetAttrs`,
  `GT_GetGadgetAttrs`, `DrawBevelBox`, `GT_RefreshWindow`, `GT_BeginRefresh`.
- **Menus: in the desktop's bar.** Amiga menus live in the screen's title bar and open with the right button, which is
  where zdesk's bar shows a window's menus (D38 revision 2). `SetMenuStrip` sends the menu to zdesk; a pick comes back
  as `EV_MENU`. `DPY_MENU`'s text form today has no sub-items, check marks, mutual exclusion, disabled items or
  Amiga-key shortcuts and is capped at 512 bytes, so it grows (a new request with those flags, **displayd/zdesk change
  D2**). The Amiga-key shortcuts are handled by the runtime from `EV_KEY` (the right Amiga qualifier) without zdesk.
  The fallback, menus drawn by the runtime in a pop-up `WK_DIALOG` window with the pointer grabbed, is what custom
  screens use anyway (4.5).
- **Requesters:** `EasyRequest`, `AutoRequest`, `BuildEasyRequest`/`SysReqHandler` as small `WK_DIALOG` windows drawn by
  the runtime; `Request` (a requester inside a window) in the window's canvas; `DisplayAlert` as a dialog.
- **ASL requesters** (`asl.library`, built in): the file requester as a guest dialog in the familiar ASL layout,
  listing the prefix's volumes and assigns and Zenix folders through them (5.1), with patterns (`#?.txt`, dos's
  `MatchPattern`); the font requester over `FONTS:`; the screen-mode requester over the D55 modes. A later choice is to
  show the desktop's own file dialog instead (consistency against the Amiga look): a question (11).

### 4.7 The fallback: a virtual Workbench window

For a program that does not behave as separate windows (it draws on the Workbench screen, opens windows that overlap
on purpose, uses a backdrop window as its whole interface), the per-program setting `screen = window` puts the whole
pretend Workbench screen into **one desktop window** of 640 x 256 (Wine's "virtual desktop"): the runtime's Intuition
manages the windows inside it with the custom-screen layers of 4.5, drawn into one canvas. It costs that code path
only, which custom screens need anyway.

## 5. dos.library and files

### 5.1 Amiga paths on Zenix folders

Guest mode reads and writes **real Zenix files** with the user's own permissions (no in-memory volume, no lost
writes). Each Amiga name maps to a Zenix folder:

| Amiga name | Zenix folder (default) |
|---|---|
| `SYS:` (and `C:` `S:` `L:` `LIBS:` `DEVS:` `FONTS:` `LOCALE:` `ENVARC:` `Prefs` as its folders) | the prefix's `SYS` folder (5.2) |
| `PROGDIR:` | the program's own folder |
| `Work:` | the prefix's `Work` folder (where programs are installed) |
| `Home:` | the user's home folder |
| `ENV:` | the prefix's `ENV` folder, filled from `ENVARC:` at the guest's start (no RAM disk needed) |
| `RAM:`, `T:` | a per-user folder under `/tmp` |
| `Zenix:` | `/`, so any Zenix file has an Amiga path (`Zenix:home/ann/doc.txt`) |
| a mounted Amiga disk (D31 FFS, D32 PFS3) | its own volume name, so `Workbench3.2:` or `DH1:` paths in a program's settings still work |

ZINE's `zpath.c` (assigns with up to three folders each, followed through each other) is the base; guest mode lifts
its limits (8 assigns of 95-byte paths are too few for a prefix) and reads them from the prefix's `assigns` file;
`Assign` from the program (ZINE's `Execute` already does one) changes them for this run, `Assign` in the prefix's
`S:User-Startup` (read once, only its `Assign` lines) permanently. Names: AmigaDOS's rules as ZINE has them (without
case, Latin-1 names as UTF-8 on the disk: 16.10); protection bits from the Unix mode; file comments (`SetComment`) and
the bits Unix lacks (`P`, `S`, `A`, `H`) in a small hidden file per folder (`.zine-attr`), or dropped: a question of
effort, not of design. `Lock`, `Examine`/`ExNext`/`ExAll`, `Seek`, `Rename`, `CreateDir`, `DeleteFile`, `SetProtection`,
`Info` (sizes from Zenix's `statfs`), `NameFromLock`, `ParentDir`, `MatchFirst`/`MatchNext`, notifications
(`StartNotify`, polled or from D16 events later) map onto Zenix calls one to one.

### 5.2 The prefix

A **prefix** is one folder holding a whole pretend Amiga system for one user, `~/.zine/default` unless a program's
setting names another (Wine's `~/.wine`):

```
~/.zine/default/
    SYS/        C/ S/ L/ Libs/ Devs/ Fonts/ Locale/Catalogs/ Prefs/ Envarc/   (empty at first: our own libraries are built in)
    ENV/
    Work/       one folder per installed program
    assigns     NAME: FOLDER [FOLDER...] lines
    programs    per-program settings: mode (guest, take-over, ask), frame (amiga, desktop), screen (window, own),
                library overrides (6.1), stack size, the program's icon for the desktop
```

`zine -g` creates it on first use. A second prefix keeps, for example, a user's own MUI 3.8 setup apart from an
OpenMUI one.

### 5.3 Installing from an .lha

`zine install ARCHIVE.lha [--prefix P]` (and "Install" on an archive in the file view, D48):
1. D33 unpacks it into a temporary folder; nothing is run.
2. The usual Aminet layouts are recognised: the program's folder (with its `.info` icons) goes to `Work:NAME`;
   `Libs/*.library` and `Libs/*/` to `SYS:Libs` **only if newer** than what is there (the version from the file's
   `$VER:` string or its resident tag, as AmigaOS's Installer compares them, `workbench-libraries.md` *read*);
   `Fonts/` to `SYS:Fonts`; `Catalogs/LANG/` to `SYS:Locale/Catalogs/LANG`; `Prefs/Env-Archive` to `ENVARC:`; `C/`
   to `SYS:C`. A list of what went where is kept (`Work/NAME/.zine-installed`) so `zine uninstall NAME` can undo it
   (libraries others still use stay).
3. The program appears in zdesk's "Amiga" menu and as a file the file view runs.
4. **Archives with an Installer script**: the script language (a small Lisp) is public through its documentation;
   the first version reads the script only for the file copies it can do safely and shows the rest; running the real
   Installer program in a guest, as Wine runs a real setup.exe, comes when guest mode can run it (it is a GadTools
   program of its own; Commodore's binary is not ours to ship, the user may have it).

## 6. Libraries the program brings

### 6.1 Built-in and native

Because the program's 68k code runs as it is, **a third-party disk library is just more 68k code**: ZINE already
loads one with `LoadSeg` and `InitResident` (16.8) and it calls our exec, graphics and intuition like the program
does. So `reqtools.library`, `xpkmaster.library`, `iffparse`-using libraries, `muimaster.library` and their classes
run as they are, **as far as our libraries under them behave like AmigaOS's**. That is the whole game: every library
we make complete lets a whole family of disk libraries work unchanged.

The prefix's `programs` file chooses per library (Wine's overrides): **built-in** (ours), **native** (the file in
`LIBS:`), or **native, then built-in**. Defaults:
- built-in, always: exec, dos, graphics, layers, intuition, keymap, input/console/timer/keyboard/gameport devices
  (they are the runtime itself);
- built-in, native allowed: gadtools, asl, utility, diskfont, locale, icon, workbench, iffparse, commodities,
  datatypes, mathffp/mathieee*;
- native by default: everything else (third-party libraries).

**The user's own AmigaOS libraries:** the partner owns AmigaOS 3.1 and 3.2. Like Wine using native DLLs from a real
Windows, a user may point the override at their own copies (`asl.library` from their Workbench disk; even ROM
modules such as `gadtools.library` read from their Kickstart in the machine). That is the user running their own
licensed code, never shipped by us, and a strong cross-check of our built-ins. With D41 the ROM's pages would need to
be readable by the guest (part of K1's mapping). Clean room is unaffected: we run that code, we never read it.

### 6.2 What a disk library needs from us

From the autodocs, what typical libraries call beyond a simple program: `MakeLibrary`/`SetFunction`/`SumLibrary`
(ZINE has), semaphores between tasks (has), `AllocVec`/pools (has), `ObtainSemaphoreShared`, `utility.library`'s
tags and hooks (`CallHookPkt`, `NextTagItem`, `GetTagData`, `FindTagItem`, `PackBoolTags`), BOOPSI (`MakeClass`,
`AddClass`, `NewObject`, `DoMethod` through the class hook, `SetAttrs`/`GetAttr`, the public classes `rootclass`,
`imageclass`, `gadgetclass`, `propgclass`, `strgclass`, `buttongclass`, `frbuttonclass`, `groupgclass`, `icclass`,
`modelclass`, `sysiclass`, `frameiclass`, `fillrectclass`, `itexticlass`), layers' clip regions, `AllocBitMap` with a
friend bitmap, `ObtainPen`/`ReleasePen`, `BltBitMapRastPort`, `BltMaskBitMapRastPort`, `locale.library`'s
`OpenCatalog`/`GetCatalogStr` (catalogs from `LOCALE:Catalogs`, falling back to the built-in English strings),
`iffparse.library` (MUI's clipboard and settings), `timer.device`, `commodities.library` (an application's hotkeys:
`CxBroker` working inside the guest only) and `workbench.library` (`AddAppWindow`/`AddAppIcon`: accepted, nothing
dropped on them until the broker of 3.5).

### 6.3 MUI

- **MUI 3.8** (Stefan Stuntz; shareware, closed source): the user's own registered copy goes in the prefix
  (`SYS:Libs/muimaster.library`, `MUI:Libs/mui/*.mcc`, the key file, `ENVARC:mui`). We never ship it and never read
  its code; it is the hardest native library to run and the best proof that our layer is right. It needs everything
  in 6.2, BOOPSI in full, and behaves best on a custom screen or the Workbench with enough pens.
- **OpenMUI** (the partner's open MUI 3.8 work-alike, `creep-ltx/openmui`, AROS Public License): the **MUI provider
  guest mode can offer** (Wine's wine-mono idea; *as built in 16.3: its own package in `/lib/zine/openmui`, the second
  folder of every prefix's `LIBS:`, not a `zine install-mui`*): installed once, and any MUI program runs
  without the closed original. Its licence lets it be shipped as a separate package (a 68k library loaded by the
  guest is a separate work from Zenix's GPL code; to confirm with the partner). It gives both projects a shared test
  bed: a program that runs with MUI 3.8 and not with OpenMUI in the same guest is an OpenMUI bug, and the reverse is a
  guest-mode bug.

## 7. Memory and safety

- **Chip and fast RAM:** the runtime keeps exec's own `MemHeader`s over a few large regions it gets from Zenix
  (`SYS_memalloc`: a fast arena of 512 KB that grows in 512 KB steps; a chip arena that grows in 64 KB steps when
  `MEMF_CHIP` is asked for), because Zenix gives a process at most 16 regions (`NREG`) and Amiga programs allocate
  thousands of small blocks. `AvailMem` answers what the arenas have plus what Zenix's free memory would give, so
  programs that check for room before a big allocation are not refused needlessly. `MEMF_CHIP` is honoured (canvases,
  sprites, audio data, images for the blitter); the program's own chip memory is real chip RAM, so a program that
  hands it to `audio.device` (through `sndd` later) or to displayd works.
- **On a machine without fast RAM** (the stock A1200) every arena is chip RAM and the canvases compete with the
  desktop's; it works for small programs. The minimum to aim at: a stock A1200 with 4 MB fast (the Zenix target,
  feedback "Zenix speed and size").
- **A guest's cost** (*proposed*): the runtime's code about 120-180 KB once (shared code, D13) with all of section
  4-6; its data and bases about 40 KB a guest; a 400 x 200 window's canvas 40 KB of chip RAM at 4 planes. A small
  GadTools tool in all: about 150 KB of fast RAM and 40-80 KB of chip RAM.
- **With D41 on** (a 68030, 040 or 060 with an MMU, protection switched on): the guest is a protected process; a stray
  write inside the program or a library ends that guest only, with D41's line; the desktop and other programs go on.
  A touch of the custom chips ends it with the "run it with zine -t" message (3.4). The only extra exposure is page 0,
  read only (K1).
- **Without an MMU:** as for every Zenix program, a bad pointer can damage anything (D8, limits.md "The no-MMU limit");
  Amiga programs were written for exactly that world and are, on the whole, careful with memory. The runtime adds
  exec's own checks (a `FreeMem` of memory it never gave stops the guest with a message, as ZINE does now).
- **No privilege:** unlike take-over mode, a guest needs no root and no `zine` group: it can do nothing a Zenix
  program cannot.

## 8. Changes outside the runtime

| | Where | What | Size (*proposed*) |
|---|---|---|---|
| **K1** | kernel: `proc.c` switch, D41's page 0 | a guest's longword at address 4 written on the switch to it; page 0 (and, if the user's own ROM modules are used, the ROM) readable to guests under D41 | about 100-200 bytes |
| **K2** | kernel: the vectors, D16's delivery | privilege violation, line-A, line-F, illegal, FPU unimplemented delivered to a guest's handler; the signal stack check accepts the guest's regions | about 400-600 bytes |
| **K3** | kernel: the switch | FPU state saved and restored for processes marked as FPU users, lazily | about 200-300 bytes |
| **D1** | displayd and libdisplay | `DPY_CANVAS` (a window shown from the client's planar bitmap, changed rectangles), held planes as D55's, window kind `WK_GUEST` | 3-5 KB of displayd |
| **D2** | displayd, zdesk | menus with sub-items, check marks, disabled items, shortcuts, more than 512 bytes | 1-2 KB |
| | `zine` | `-g` (guest), `-t` (take-over), the mode chosen by the prefix or by where it was started; `install`, `uninstall` | a few KB |

**The kernel's size is the tight part:** the mount tests' floppy has 856 bytes left after D55 (DESIGN D55 "As built"),
and K1-K3 together are about 0.7-1.1 KB. Either K1-K3 are left out of the floppy's kernel (`-DNO_GUEST`, as the demo
floppies build displayd `-DNO_SCREEN`), or the budget is found elsewhere first. K1-K3 need the usual two independent
reviews (they touch the context switch and the fault path).

**How the mode is chosen:** started from the desktop (an icon, the file view, zdesk's menu), a program runs as a
guest; typed at a text console, as today, it takes over the machine. The prefix's `programs` file and the options
`-g`/`-t` override both. A guest that turns out to want the machine says so in one line and ends; it never takes the
machine by itself (that still needs the `zine` group and the console).

## 9. A realistic order of steps

Each step is a milestone the partner can see on the desktop, tested in FS-UAE with the cage rig (`tools/zine-*-test.sh`
style) and then on the A1200 and the 1260. Test programs are **our own** (written in C with the NDK's names, built by
the project's 68k compiler) or freely licensed Aminet programs fetched by a test script, never committed as binaries.
Hours are the helper's own, *proposed*.

| Step | What the partner sees | Work | Test programs | Kernel | Hours |
|---|---|---|---|---|---|
| **0. Groundwork** | `zine -g hello` prints "hello" in the terminal, from a guest | split the runtime (3.3), user-mode task switch, the arenas, real-file dos with the prefix and assigns, K1-K3 | our `ghello` (dos `Printf`), ZINE's existing CLI tests in guest mode | K1, K2, K3 | 12-16 |
| **(a) A window** | an Amiga window on the desktop with text, an Amiga frame and a close gadget that works | `OpenWindowTagList` on the public screen, the canvas and `DPY_CANVAS`, the frame, IDCMP from events (`CLOSEWINDOW`, `RAWKEY`, `VANILLAKEY`, `MOUSEBUTTONS`, `NEWSIZE`), `WK_GUEST` | our `gwin` (draws text and boxes, echoes keys, resizes) | none more | 12-16 |
| **(b) GadTools** | buttons, check boxes, cycle, string and slider gadgets that respond; a menu in the desktop's bar | Intuition's gadgets, GadTools' 12 kinds drawn and handled, menus (D2), Amiga-key shortcuts, `EasyRequest` | our `ggad` (one of each gadget kind, a menu with sub-items and check marks) | none | 25-35 |
| **(c) A real tool** | a real Aminet program running side by side with Zenix programs | graphics completeness (`Area*`, `Draw`, `PolyDraw`, `BltTemplate`, `ScrollRaster`, `ClipBlit`, `BltBitMapRastPort`), clip regions, `timer.device`, `icon.library` and the Workbench start message (tooltypes), `locale` with built-in strings, the 10 Hz tick | **VClock 1.9a** (`util/time/vclock-1.9a`: "VCLOCK and source is in the PUBLIC DOMAIN", a resizable seven-segment clock using `timer.device` and graphics' `Area` functions); then a calculator and a text viewer chosen from Fred Fish disks or Aminet with source and a free licence (each licence read from its readme before use: candidates are listed for the partner, none fetched yet) | none | 20-30 |
| **(d) Installing** | `zine install` of an .lha, the program in zdesk's Amiga menu, an ASL file requester picking a Zenix file | the prefix tools, the install rules of 5.3, `asl.library` (file, font, screen mode), `reqtools.library` as a native library test (freely distributable; its readme decides whether a test may fetch it) | the step (c) programs installed from their archives; our `gasl` | none | 20-30 |
| **(e) MUI** | a MUI program running, first with OpenMUI, then with the partner's own MUI 3.8 | BOOPSI in full, the classes of 6.2, `utility`, `iffparse`, `commodities`/`workbench` inside the guest, `ObtainPen`, `AllocBitMap` friends, layers' clip regions everywhere | OpenMUI's own demo programs; a small free MUI program; the partner's MUI programs by hand | none | 50-80 |
| **(f) Custom screens** | a program on its own screen (a paint program, a game's options screen), Left Amiga+N back to the desktop | D55 screens from `OpenScreen`, full overlapping layers, the runtime drawing title bar and menus there, the virtual Workbench window (4.7) | our `gscreen` (two overlapping windows on a 32-colour screen) | none | 20-30 |

**In all about 160-240 hours** for (0) to (f), 140-200 without (f). Each step ends merged and tested before the next
starts (one helper at a time). The first milestone is (0) + (a), about 25-30 hours.

Calls missing at any step are found the way ZINE finds them today: the stop line names the library and the function
("NAME called graphics.library `AreaEllipse` (offset -186), which guest mode does not have yet"), and `/var/log/zine`
collects them; that list drives the order of work after (c), as the Top 100 drove the demos.

## 10. Risks

- **The long tail.** Intuition, layers and BOOPSI are where AmigaOS behaviour is subtle (refresh order, gadget
  activation, the exact message sequence MUI and others rely on). Our built-ins follow the autodocs; where a program
  relies on behaviour the autodocs do not state, only testing finds it. The native-library cross-check (6.1, the
  partner's own OS 3.x libraries) is the best defence, and the reason to keep it possible.
- **No MMU, no isolation.** On the stock A1200 and on a PiStorm whose Emu68 has no 68k MMU (D130: ours has one), a guest that pokes the chips
  or writes through a bad pointer can damage the desktop or Zenix. On the PiStorm A1200 (one of the three test machines)
  guests run as trusted as any other program. Known take-over programs are caught by name or by their library
  calls first.
- **The kernel's size** on the mount tests' floppy (section 8).
- **Speed on a 14 MHz 68020:** drawing by the CPU into chip RAM canvases, then a blit to the screen, is about what
  Intuition itself costs for smart-refresh windows, plus the blit; fine for tools, possibly slow for programs that
  redraw large windows every frame. To be measured at step (a) on the real A1200, not claimed from an emulator.
- **Two copies of the library code** (take-over and guest builds) could drift apart if the split of 3.3 is not kept.
- **Colours:** a 16-colour desktop with fixed pens limits programs written for 8-colour Workbench screens with their own
  palettes (icon-heavy or picture-heavy tools look wrong). Custom screens (f) and per-program screen settings help.

## 11. Questions for the partner

*Answered 2026-11-17 (decisions.md "The order to 1.0, and D57"): yes to every default below; colours 0-3 Workbench-like
as an option; OpenMUI as its own package; the user's own AmigaOS libraries as an option, never shipped; building
approved 2026-12-06 ("Zine (just like wine), yes"), steps 0 and (a) first.*

1. **Is guest mode the direction** for "Amiga GUI programs on the desktop", next to take-over mode for demos? (This
   note's default: yes, both, chosen by where a program is started.)
2. **One process per Amiga program** (crash isolation with D41, no sharing between Amiga programs until a broker), or
   **one shared Amiga session** where all Amiga programs live together as on AmigaOS (sharing ARexx ports, public
   screens and the clipboard from the start, one crash ends all)? Default: one process each.
3. **Frames:** Amiga windows with their own Amiga frames and gadgets (they look like AmigaOS and every program works),
   or zdesk's frames like every other desktop window (consistent, but border gadgets break)? Default: Amiga frames,
   zdesk's as a per-program setting.
4. **File requesters:** the ASL look (Amiga programs look like Amiga programs), or the desktop's own file dialog?
   Default: the ASL look.
5. **The desktop's first four colours:** should the looks keep colours 0-3 close to the Workbench 2.x grey, black, white
   and blue, so old programs look right on the desktop?
6. **MUI:** is OpenMUI meant to be the MUI that guest mode offers (installed on demand, shipped as its own package
   under its own licence), with the user's own MUI 3.8 as the alternative?
7. **The user's own AmigaOS libraries** (from their Workbench disks or Kickstart ROM, never shipped): may guest mode
   offer to use them, as Wine uses native Windows DLLs? It is the best compatibility check we can have.
8. **Which programs** would you like on the desktop first? A short list (a clock, a calculator, a text viewer, an
   editor, a mod player, IBrowse, a paint program...) decides the order after step (c) better than a guess.
9. **Approval:** may this be built in the order of section 9, step (0) + (a) first (about 25-30 hours, three small
   kernel changes with two independent reviews before building)?

*Written 2026-11-17 as a design study: Zenix facts read from main `6bc369f`, AmigaOS facts from the public autodocs,
the NDK 3.2's interface files and the knowledge base's AmigaOS 3.1 study notes, other projects from their public pages
(vamos, Janus-UAE, Emumiga, AROS, Wine) the same day. Nothing measured; every number proposed.*

## 12. Revision 2 (2026-12-07): steps 0 and (a) against today's main

This section is the plan being built on branch `d57guest`. Where it differs from sections 3-9, it wins; the reasons
are given.

### 12.1 What changed in Zenix since revision 1, and what it means here (*read*, main `3d5c0ac`)

| Since 6bc369f | What it means for guest mode |
|---|---|
| **D60 full protection** (stages 0-7): every process, servers included, has its own translation tree; a buffer in a request is lent to the server only while the request is held (`SYS_peer`, `SYS_callv`); the kernel's memory is never in a tree | A guest is an ordinary protected process: it sees its own memory, page 0 only if K1 grants it read only, never the chips or another process. Nothing of D60 changes for it. |
| **D69 (stage 7)**: with protection on, displayd has no register page; each blit is a record the kernel checks (`CON_BLIT`): every channel must lie in **one block of the display server's own chip RAM**; Copper lists live in kernel arenas | displayd cannot blit from a guest's canvas in place (revision 1's `DPY_CANVAS`, the planes held with `CON_HOLD`). Revised: the server copies the changed rectangle at the request into chip RAM of its own and draws it like an image (12.5). No change to D69's rules. |
| **D65 native RTG** (Zenix's own card drivers) and D43: on a card the screen is a chunky pens bitmap shown by the driver | The copy goes through displayd's image path (`bm_image`), which already turns planar pixels into a card's pens: the canvas is planar everywhere. |
| **D66 UI scaling**: programs see the logical size (`dpy_w`, `dpy_h`), displayd enlarges | The canvas is in logical pixels; an Amiga window is enlarged with the rest of the desktop. |
| **D62**: the desktop in 8 or 16 colours, super-hires on AGA | The canvas's depth is the hello's depth (3 or 4; 4 on a card, whose desktop has 16 pens). |
| **D68**: the debugger's kernel part loaded on demand | zdb attaches to a guest like any process. K2 keeps D54's order in `exc_c`: a traced process's breakpoint (`ILLEGAL` 0x4AFC) and a trace go to the debugger first. |
| **D13 shared code** is used only by `/tests` programs; commands are ZEXE | The runtime is a ZEXE program, `/lib/zine/guest`; a second guest pays for its code again (its size in 12.8). |
| **Sizes**: kernel.bin 243,892 bytes against the budget's TOTAL 244,200 (308 bytes left), ROOM 800 on the mount tests' floppy; zine.blob 146,544 | K1-K3 raise the kernel's budget lines in the commit that grows them (CLAUDE.md "Measure"); the take-over blob must stay the same size within a few bytes (12.2's split moves code, it adds none). |

### 12.2 The runtime and the split

- **`zine -g PROGRAM [ARGS]`**: zine (set-user-id root for take-over) handles `-g` before anything else: it sets its
  user id back to the real one (`SYS_setuid(ruid)`: a guest never runs as root unless root started it), spawns
  `/lib/zine/guest PROGRAM ARGS` on the same descriptors, waits, and exits with its status. A guest ended by a fault
  (139) gets one line from zine: "zine: NAME ended by a fault (a program that touches the hardware needs the whole
  machine: zine -t NAME)". `-t` is the explicit take-over (today's behaviour, also without an option). Take-over pays
  only those few instructions in zine.
- **One source, two builds, as far as this milestone needs**: the pure parts the guest uses are moved out of the
  take-over files into shared ones, unchanged in behaviour (the one change: bmem.c's list of headers is a pointer the
  build sets instead of the constant address; the blob is measured before and after: review B 7), built into both the blob and the runtime:
  `user/zine/bcore.c` (exec's lists, `RawDoFmt`), `user/zine/bmem.c` (MemHeaders, `Allocate`/`Deallocate`,
  `FreeMem`'s checks, `TypeOfMem`, `AllocVec`, the pools; the list of headers a pointer the build sets),
  `user/zine/bdraw.c` (RastPort text, fills, lines and pixels, `TextLength`, the pens, `SetFont`/`AskFont`, topaz 8
  from `zfont.h`),
  and the existing `hunk.c`, `zpath.c`, `lvo.c`/`lvo40.c`. The stub macro (`CF`: a library vector's registers onto
  the C stack) moves into `user/zine/zcf.i`, included by both `.S` files. **New, guest only** (the "(2')" of 3.3):
  `guest.c` (the start, the prefix, the loader's memory, the bases and their jump tables, the stop line),
  `gexec.c` (tasks as coroutines, signals, ports, the arenas, `Forbid`/`Disable` as counters), `gdos.c` (files),
  `gintui.c` (intuition and graphics glue: the public screen, windows, the frame, IDCMP, the canvas; its drawing calls are in
  `gdraw.c` since 2026-12-28, which the whole-machine mode's layers.library shares, d29 16.25), `gstub.S`
  (the stubs, the switch, the fault entry). Tasks and dos are written again rather than shared: the take-over ones
  are built around the supervisor switch and the in-memory volume (3.3's "where a function mixes"); sharing them is
  later work, and the rule stays: a fix to a shared function helps both.
- **A call guest mode lacks** stops the program with one line on its error output, named from the LVO tables:
  "zine: NAME called intuition.library DrawImage (offset -114), which guest mode does not have yet", and the guest
  ends with status 3.
- **The bases**: ExecBase and the library bases (exec, dos, graphics, intuition; `utility` and others answer
  `OpenLibrary` with 0 in this milestone unless listed in 12.4/12.6) are in the guest's own memory, each with a full
  jump table of its library's slots: listed functions `jmp` to their stubs, every other slot a `jsr` to the
  missing-call stop. `SysBase->ChkBase` is deliberately wrong (3.4).

### 12.3 The kernel: one system call, `guest` (103), for K1, K2 and K3

`guest(op, a, b)`:
- op `GUEST_ON` 1, a = the long the program wants at address 4: the calling process becomes a guest until it ends ->
  the AttnFlags the boot recorded (the CPU and FPU bits a guest's ExecBase reports), or -EINVAL (a second call, op
  unknown, a not in the caller's own memory or odd, or a long at a whose ChkBase (a + 38) is its complement: a valid
  ExecBase is refused), -ENOMEM (no kernel memory for the FPU's area, or no grant entry for page 0 under D60).
- op `GUEST_CACHE` 2: the caches flushed as after a program's load (`cache_flush_code`: the data pushed, the
  instruction cache and Emu68's translations dropped) -> 0. Any process; the runtime calls it after loading the
  program and building the jump tables, and for `CacheClearU`/`CacheClearE`/`CacheControl` and an emulated `movec` to
  CACR (review A 1, review B 1).

- **K1, address 4**: `struct proc` gets `u32 g4` (0: not a guest). The switch in `schedule()` writes `*(u32 *)4 =
  n->g4` when the process coming in has one, and **0 when the process leaving had one and the one coming in has none**
  (one test of each for everyone, a store only around a guest); `GUEST_ON` writes it at once; `machine_reset`, the
  keyboard's reset and a panic write 0 first. A guest could rewrite its ExecBase after `GUEST_ON` into one the ROM
  would believe at a reset (ColdCapture run in supervisor mode): so no guest's long is ever left at address 4 when a
  reset can come from the kernel (review A 2). Without an MMU any process can write address 4 anyway (D8). Nobody else reads address 4 in Zenix (*read*: kernel and servers; the boot loaders read it under AmigaOS only,
  before Zenix). With memory protection on, the guest's tree shows a page of
  its own at address 0 (read only until 23.19; since the audit of 2026-12-24, ZINE-03: a kernel page, `struct proc`'s `g0`, zeros but
  the long at 4; before, the machine's page 0): the real address 4 stays 0, so a keyboard that resets without a warning
  never finds a guest's pointer.  A take-over session writes its own
  ExecBase at the real address 4; without protection the next switch to a guest writes the guest's again.
- **K2, faults to the guest**: in `exc_c`, before the kill: a guest whose fault is vector 4 (illegal), 8
  (privilege), 10 (line A) or 11 (line F), in a frame of format 0 or 2, and that catches SIGILL without having it
  blocked, gets a signal frame built by a small function of its own (not `sig_deliver`, which delivers the lowest
  pending signal: review A 5): the `struct sigframe` grown at its end by `u32 vec` (`size` 88, `SIGFRAME_GUEST`; every
  other frame stays 84), the same checks of the user stack, d0 = SIGILL, a0 = the frame. The frame's PC is the
  faulting instruction, so the handler can emulate it, edit the saved registers and the PC, and `sigreturn`
  (`sig_return` restores all of them). D54: a traced guest's emulated instructions go to K2 first; only an `ILLEGAL`
  (0x4AFC, zdb's breakpoint) and the trace go to the debugger (review A 7). Vectors 5, 6, 7 and the 060's
  60 are not reflected (the TRAPs are since 23.19, the 060's 61 since 29.16): such a guest ends (139); a `trap #0` is a Zenix system call (review A 16, 17). Every other case (another
  vector, SIGILL blocked because the handler itself faulted, a non-guest) is killed as today, status 139. The runtime
  emulates `move sr,Dn` (the user byte), `movec` from VBR (0) and CACR (0; since 22.14 the caches on), `movec` to CACR (ignored), and `rte` at the
  end of a `Supervisor()` function; anything else stops the guest with "NAME needs the whole machine (a privileged
  instruction): zine -t NAME". The 68040/060's missing FPU instructions are not emulated in this milestone (their
  stand-ins from ZINE come later); such a program stops with the same line.
- **K2, the stack check**: the guest's tasks run on stacks in its own regions (12.4). `stack_bad()` (every switch,
  system call and tick) and its fast test `stack_user_suspect` (review A 6, B 8) accept a guest's user stack pointer
  inside any of its regions (`reg[]`) as well as its stack block; the guard words at the stack block's bottom are still checked. `sig_deliver`'s 512-byte rule applies only
  inside the stack block, as now. The runtime keeps a guard long at the bottom of each task stack and checks it at
  every task switch.
- **K3, the FPU**: on a machine whose AttnFlags have an FPU, `GUEST_ON` takes 324 bytes of kernel heap (the 216-byte
  `fsave` frame, eight 12-byte registers, three control registers) into `struct proc`'s `fpu`. **Eager, not lazy**
  (review A 3): a switch away from a process with an area saves its state there and resets the FPU (`frestore` of a
  null frame), a switch to one restores it. So no other process (a hand-written one, a take-over session) ever sees
  or changes a guest's FP registers, and no pointer to a dead process's area exists. The save is ZINE's (16.16):
  `fsave` first (it takes no pending exception and leaves the FPU idle, so the `fmovem` after it cannot fault in the
  kernel: review A 4), the registers only when the frame is not null (byte 0; byte 2 on the 68060); the restore the
  registers, then the frame. On a 68060 whose FPU is still off in the PCR nothing is touched (the PCR read only on a
  68060). Cost for non-guests: one test of `old->fpu` and one of `n->fpu` at a switch.
- **Size**: about 600-800 bytes resident, plus 8 bytes in each of the 32 process slots, measured at the build; the
  budget lines grow in the same commit. Review A 8 asked for K2, K3 and `GUEST_ON` as an on-demand part like D68's;
  taken as a later improvement if the measured size hurts (the switch's tests stay resident either way), said in the
  report. `-DNO_GUEST` for the mount tests' floppy only if ROOM would be broken.
- **Frozen**: the call's number, ops 1 and 2 and their answers, `struct sigframe`'s `vec` at 84 (`SIGFRAME_GUEST` 88:
  only in a guest's SIGILL frame); D16's "faults have no handlers" holds for every process that did not call
  `GUEST_ON` (docs/frozen-interfaces.md, docs/claims.md, claimed in a commit of their own first: review A 10).
  `struct proc`'s new fields are internal.

### 12.4 exec and dos for step 0

- **Memory**: exec's MemHeaders (bmem.c) over arenas from `memalloc`: a fast arena of 64 KB at the start (chip when
  the machine has no fast RAM), more in doubling steps (64, 128, 256 KB...) when a request does not fit; a request of
  more than half an arena step gets a region of its own (canvases, big buffers), given back when freed. `MEMF_CHIP`
  gets chip arenas (32 KB, doubling). At most 10 of the process's 16 regions are arenas and 6 are blocks of their own
  (`NREG`; review A 12, B 9); past that an allocation fails as on a full Amiga, said once. `AvailMem` answers the arenas' free bytes plus what Zenix's free memory
  (`meminfo`) would give. The hunk loader's memory comes from the same arenas (`MEMF_CHIP` hunks too).
- **Tasks** (`gexec.c`): exec's Task structures in the arenas, `TaskReady`/`TaskWait` as exec has them; the switch is
  a user-mode coroutine swap (`d2-d7/a2-a6` and the stack pointer, in `tc_SPReg`). Cooperative: a task gives the CPU
  away in `Wait` (and the calls that wait on it), and at once when it readies a task of higher priority (`Signal`,
  `PutMsg`, `ReplyMsg`) unless `Forbid`; `Forbid`/`Disable` are counters. `AddTask`, `RemTask`, `FindTask`,
  `SetTaskPri`, `CreateNewProc` (a dos process: its own `pr_MsgPort`, CLI fields empty), `Exit` from a task ends that
  task. The main task's stack: 32 KB (Amiga programs ask 4 KB by default; the runtime's own C code and a signal frame
  run on the task's stack too; the `programs` file of 5.2 will set it). The main task is a Process with a real CLI
  (`cli_CommandName`, `cli_DefaultStack`, `cli_Module`, `cli_Interactive`), `pr_MsgPort`, `pr_WindowPtr` -1,
  `pr_CIS`/`pr_COS`, entered with d0/a0 the argument line ended by a newline and 4(sp) the stack size (review B 6).
- **Waiting**: when no task is ready, the runtime reads the display's event ring (12.6) and calls `evwait` on the
  display port and the earliest timeout (`Delay`), at most 20 ticks: a Ctrl-C between the runtime's look and the
  wait is seen within 0.2 s (review B 3); a signal during the wait ends it at once. An idle guest wakes 5 times a
  second for a few instructions.
- **Ctrl-C**: SIGINT is caught; it sets `SIGBREAKF_CTRL_C` on the main task, folded in by `Wait`, `SetSignal`,
  `GetMsg` and the idle wait (review B 4), as AmigaOS's console does. SIGTERM ends the guest. `zine -g` ignores SIGINT
  while it waits for its guest (review B 3).
- **dos** (`gdos.c`): files are Zenix files through Zenix descriptors (a FileHandle's `fh_Args` is the descriptor);
  `Open` (`MODE_OLDFILE`, `MODE_NEWFILE`, `MODE_READWRITE`), `Close`, `Read`, `Write`, `Seek`, `Input`, `Output` (the
  guest's descriptors 0 and 1), `PutStr`, `VPrintf`, `VFPrintf`, `FPuts`, `FPutC`, `FGetC`, `Flush`, `IoErr`,
  `SetIoErr`, `Lock` (a lock holds its Zenix path, never a descriptor: `NFD` is 16; review B 9), `UnLock`, `DupLock`,
  `Examine`, `CurrentDir`, `DeleteFile`, `Delay`, `DateStamp`, `Exit`, `GetArgStr`, `Cli`, `IsInteractive`,
  `FilePart`, `PathPart`, `AddPart`, `CreateNewProc`. `IoErr` is per process (`pr_Result2`). Names are Latin-1 bytes
  as the program gives them (UTF-8 conversion, `ExNext`, `ReadArgs` and the rest of review B 13: step (b)). Names go through the assign table: `NAME:rest` -> the assign's Zenix
  folder + rest (the first folder of a multi-folder assign holding the name, as `zpath.c` does); a name without a
  volume is relative to the current directory (the program's folder at the start, as a CLI's `cd` would be). AmigaDOS
  names are case-insensitive: an exact match first, then the folder is read for a case-insensitive one (zpath's rule).
- **The prefix** (5.2): `~/.zine/default` (`$ZINE_PREFIX` names another), made at the first `zine -g` with `SYS/`
  (`C S L Libs Devs Fonts Prefs Envarc`), `ENV/`, `Work/` and an `assigns` file. Built-in assigns: `SYS:`, `C:`, `S:`,
  `L:`, `LIBS:`, `DEVS:`, `FONTS:`, `ENVARC:` (the prefix's `SYS` folders), `ENV:`, `Work:`, `PROGDIR:` (the
  program's folder), `Home:` (`$HOME`), `RAM:` and `T:` (`/tmp/zine-UID`, made at the start with mode 700),
  `Zenix:` (`/`). `T:`'s folder is used only when it is the user's own folder and not a link (review A 13). The `assigns` file adds or replaces (`NAME: FOLDER [FOLDER ...]`, `#` comments; up to 32 assigns of
  up to 12 folders, each path up to 255 bytes). `Assign` from a program and `S:User-Startup` come later.

### 12.5 The canvas and the window kind: `DPY_CANVAS` 24, `WK_GUEST` 4

- **The canvas**: each Amiga window has a planar bitmap of its whole size (frame included) in the guest's memory,
  fast RAM where there is some (the CPU draws faster there, and displayd copies from it), **plane after plane** (an
  ordinary Amiga BitMap: `BytesPerRow` one plane's line, the planes one after another; interleaving would break
  `SetRast` and programs that copy planes: review B 2). Every graphics call draws into it by the CPU, clipped to the
  BitMap, which is the window's size. `WFLG_GIMMEZEROZERO` windows are refused with the stop line in this milestone
  (they need a layer's origin; review B 11).
- **`DPY_CANVAS` 24**: a[0] the window, a[1] `struct dpycanvas *` (`size` `DPYCANVAS_FIRST` 24; `data` plane 0's
  first line; `pstride` plane k + 1 after plane k; `bpr` a plane's line; `depth` 1-4; `x, y, w, h` the rectangle of the
  inside to show) -> 0, -ENOENT (not the caller's window), -EINVAL (a rectangle outside the inside, a `bpr` smaller
  than the inside's words, depth not 1-4), -E2BIG (more than one band: the words of the rectangle's columns times its
  lines times the depth above 16 KB), -EFAULT, -ENOMEM. **One band a request** (review A 11: a 14 MHz displayd never
  copies more than 16 KB for one client at once); the runtime sends a big change as several requests. displayd checks
  each plane's lines `[data + k x pstride + y x bpr, ... + h x bpr)` with `SYS_peer`, waits for the blitter
  (`blit_idle`: a blit of the last band may still read its bitmap), copies the words that cover the rectangle into a
  chip RAM bitmap of its own (one per server, grown to the largest band asked, at most 16 KB, outside the kept copies'
  budget), and draws it exactly as `O_IMAGE` draws an image: onto the visible parts of the window and into its kept copy (D38 smart refresh), or onto a card's
  pens (D43/D65), enlarged with the desktop (D66). Cost: the copy (the CPU) plus one blit per visible rectangle (the
  checked blitter under D69). No `CON_HOLD`, no new kernel call.
- **When the runtime shows**: the changed rectangle (one bounding box per window) is sent before every wait (`Wait`,
  `WaitPort`, `Delay`), and from `GetMsg`/`SetSignal` at most once in 2 ticks (a program that polls in a loop: review
  B 14). `EV_EXPOSE` (a window that turned simple refresh, D38 6.2) is
  answered from the canvas by the runtime, never by the program.
- **`WK_GUEST` 4**: a window displayd draws no frame and no shadow around (the guest draws the Amiga frame into its
  canvas); zdesk places, focuses, minimises and lists it like a normal window, and displayd keeps it on the screen as
  a normal window ("has a frame" and "is managed" are two tests in win.c: review A 11). Its size is the Amiga window's
  whole size, frame included. Any client may open one (a frameless window of the same session's user: nothing a
  `WK_DIALOG` could not already show).
- **The frame** (step (a)): the classic look drawn from the DrawInfo pens: the title bar with the close gadget at the
  left and the depth gadget at the right, the left, right and bottom borders, the size gadget at the bottom right when
  `WFLG_SIZEGADGET`; active and inactive (EV_FOCUS); `WFLG_BORDERLESS` has none (but may have a title bar: 25.2). Hit-testing: a left click released
  over the close gadget gives `IDCMP_CLOSEWINDOW`; the depth gadget sends the window to the back or front through
  zdesk (later); dragging by the title bar is step (b) (it needs a request zdesk does not have yet).
- **Pens** (changed by 22.12: the guest has the Workbench's order, the server maps): canvas pixels are the desktop's pen numbers, unmapped (a map at the drawing breaks `COMPLEMENT` and
  `ReadPixel`, and costs take-over cycles: review A 8). The DrawInfo's pens (`SHINEPEN`, `SHADOWPEN`, `FILLPEN`,
  `TEXTPEN`, `BACKGROUNDPEN`...) are the desktop palette's nearest colours to the Workbench's (`DPY_PALETTE`), so
  programs that draw with the DrawInfo look right on any look; programs that assume pens 0-3 are the Workbench's
  colours look right with decisions.md's "colours 0-3 Workbench-like" option for the looks.

### 12.6 intuition and graphics for step (a)

- **The public screen**: `LockPubScreen(NULL or "Workbench")` gives a `struct Screen` of the desktop's logical size and
  depth, `Font` topaz 8, `BarHeight` and the `WBor*` widths of the frame, its `RastPort` with a BitMap of the true
  depth and size whose planes are 0 (drawing there draws nothing), `GetScreenDrawInfo` the DrawInfo with the pens of
  12.5. A window's `BorderTop` is the screen's `WBorTop` + the font's height + 1, its right and bottom borders as wide
  as the size gadget when it has one (the autodocs; review B 11). ColorMap calls are step (b). `UnlockPubScreen`, `FreeScreenDrawInfo`.
- **Windows**: `OpenWindowTagList` / `OpenWindow` (the NewWindow and the tags `WA_Left/Top/Width/Height`,
  `WA_InnerWidth/Height`, `WA_Title`, `WA_IDCMP`, `WA_Flags` and the flag tags, `WA_MinWidth...`, `WA_PubScreen`,
  `WA_AutoAdjust`, `WA_Activate`) -> a real `struct Window` (`RPort`, `UserPort` made by the runtime when IDCMP is
  asked, `Border*`, `Width/Height`, `GZZWidth/Height`, `MouseX/Y`, `Flags`, `Title`, `WScreen`, `IFont`); a desktop
  window of kind `WK_GUEST`; `CloseWindow` (pending messages freed), `ModifyIDCMP`, `SetWindowTitles`,
  `RefreshWindowFrame`, `WindowLimits`, `SizeWindow`/`ChangeWindowBox` (the new size asked through `WS_SIZE`; zdesk
  decides), `ActivateWindow` (on a screen of the program's own it works: 25.1), `BeginRefresh`/`EndRefresh` (nothing to do: every window is smart refresh).
- **IDCMP** (4.3's table, this milestone's rows): `EV_KEY` -> `IDCMP_RAWKEY` (the code, qualifiers from `GQ_*`, which
  are IEQUALIFIER's bits; key-up with bit 7; a repeat with `IEQUALIFIER_REPEAT`) and, for a key-down whose character is
  one Latin-1 byte (Ctrl+letter 1-26, Backspace 8, Tab 9, Return 13, Esc 27, Del 127 included), `IDCMP_VANILLAKEY`
  instead when the window asks for it (AmigaOS's rule: VANILLAKEY wins where it applies, key-ups and keys without a
  character stay RAWKEY; review B 12); `EV_BUTTON` -> `IDCMP_MOUSEBUTTONS` (`SELECTDOWN`
  0x68, `SELECTUP` 0xE8, `MENUDOWN` 0x69, `MENUUP` 0xE9) unless it is a frame gadget's; the close gadget and
  `EV_CLOSE` -> `IDCMP_CLOSEWINDOW`; `EV_RESIZE` -> the canvas made again at the new size (the old pixels kept), the
  frame redrawn, `IDCMP_NEWSIZE` (and `IDCMP_REFRESHWINDOW` when the window asks for it: a smart-refresh window made
  bigger gets one for the new part, review B 10); `EV_FOCUS` -> `IDCMP_ACTIVEWINDOW`/`INACTIVEWINDOW`, the frame redrawn. IntuiMessages
  come from the arenas, each freed when replied (or at `CloseWindow`); `im_Seconds/Micros` from the clock;
  `MouseX/Y` window-relative.
- **graphics**: `Move`, `Draw`, `Text`, `TextLength`, `SetAPen`, `SetBPen`, `SetDrMd`, `RectFill`, `SetRast`,
  `WritePixel`, `ReadPixel`, `SetFont`, `AskFont`, `OpenFont` (topaz 8; other fonts later), `CloseFont`,
  `InitRastPort`, `InitBitMap`; all drawing through bdraw.c (and bnext.c's `Draw`/`WritePixel` lines move there too).

### 12.7 Memory protection, honestly

- On an MMU machine (protection on by default since D60), a guest is a protected process: a write to the custom chips,
  the CIAs, another process's memory or the kernel's faults (vector 2; since 22.14 not one to DMACON, a sprite or a colour) and ends that
  guest with D60's line; zine adds the "zine -t" hint. Page 0 is the only memory added to its view (its own copy; its to write since 23.19).
- Without an MMU (the stock A1200, a public Emu68; not D130's) a guest is as trusted as any Zenix program (D8): it can poke
  the chips. The runtime refuses what goes through libraries (`OwnBlitter`, `LoadView`, `SetIntVector`, `AddIntServer`
  on hardware levels, `AddICRVector`) with the "needs the whole machine" line; those calls are simply not in the guest's
  tables in this milestone, so they stop it as missing calls.
- The tests check both on a 68040 with protection on: `gpoke` (writes `$DFF080`, the Copper's list) and `gpeek` (reads fast RAM
  outside its own memory, since 23.47 more of it than is let through) end with status 139 and zine's hint; ghello and gwin pass there too; mmu-test and
  dpy-mmu-test are unchanged.

### 12.8 Tests, sizes and what is measured

- **Test programs** (ours, assembled with the project's toolchain like ZINE's, `tools/tests/zine/g*.S`): `ghello`
  (`PutStr`, `VPrintf`, a second task by `CreateNewProc` that prints and signals the first, a file written and read
  back through `T:` and `PROGDIR:`, `AvailMem`), `gwin` (a window on the public screen with text, boxes and a frame;
  prints each IDCMP message it gets: keys, buttons, a size it asks for itself at a key, `CLOSEWINDOW`, then ends),
  `gpoke`, `gpeek`.
- **`tools/zine-guest-test.sh`**, parts: `a` the stock A1200 with 4 MB fast (68EC020): ghello's lines, gwin on the
  desktop with zdesk (a screenshot checked by pixels: the frame, the text, the boxes; keys through CON_INPUT echoed
  as VANILLAKEY and RAWKEY; a click inside as MOUSEBUTTONS; `NEWSIZE` after its own `SizeWindow`; a click on the close
  gadget ends it); `m` the 68040 with protection on: ghello, gwin, gpoke and gpeek; `f` the 68060 with its FPU: two
  guests keep their FP registers across each other's switches (`gfpu`). Registered in `tools/check.sh` (the screenshot
  parts in `STOCK`, as dpy-test).
- **Sizes reported** at the build: kernel.bin and its budget, zine.blob (before and after the split), `/lib/zine/guest`,
  zine; the memory of a running guest (`ps`'s memory column) with ghello and with gwin; free memory on the stock
  A1200 with 4 MB fast with gwin open (FS-UAE, emulator figures).

### 12.9 The two reviews (2026-12-07), and what was done with each finding

Two independent design reviews of this section (models of the sonnet class, given the note and the code). Taken into
the text above where marked; the rest:

| Finding | Done |
|---|---|
| A1, B1: no cache flush from user mode | `GUEST_CACHE` (12.3) |
| A2: a guest's long at address 4 could make the ROM run its code at a reset | validated at `GUEST_ON`, 0 written when leaving a guest and before every kernel reset (12.3) |
| A3, A4: take-over and other processes see a guest's FPU; `fmovem` in the switch | K3 eager with a reset, `fsave` first (12.3) |
| A5: `sig_deliver` delivers the lowest pending signal; d1 lost | a K2 frame of its own, `vec` at the frame's end (12.3) |
| A6, B8: `stack_user_suspect`; signal frames on small task stacks | both checks accept a guest's regions; the main stack 32 KB; task stacks are the program's choice, as on AmigaOS |
| A7: zdb stops at every emulated instruction | K2 before the debugger except `ILLEGAL` and the trace |
| A8: size; the pen map breaks XOR and costs take-over | sizes measured and reported; no pen map (12.5) |
| A9: the page-0 grant uses a shared table entry | -ENOMEM when none is free; 8 KB pages (`MMU_PAGE8`, a test variant) not supported for guests |
| A10: claims first | claims and frozen items in their own commit before the code |
| A11: frame and management tests; one band; `blit_idle`; the budget | all four (12.5) |
| A12, B9: regions and descriptors | 10 arenas + 6 own blocks; locks hold paths |
| A13: `T:` in a shared `/tmp` | checked (12.4) |
| A14: zine's hint for status 139 | says "may" |
| A15: privilege drop and zdb | as reviewed: `setuid` sets both ids, zdb attaches |
| A16, A17: other vectors | stated (12.3) |
| A18: free order of the FPU area | eager K3 keeps no pointer to it |
| A19, B15: more tests | the fake-ExecBase refusal, a missing call's stop line, Ctrl-C, the FPU across guests (gfpu); a compiler-built program and >16 files are step (b)'s |
| B2: interleaved canvas | plane after plane (12.5) |
| B3, B4: Ctrl-C races and polling | 20-tick wait cap; folded in `SetSignal`/`GetMsg` (12.4) |
| B5: `Wait` breaks `Forbid` | the nest counts kept per task, restored when it runs |
| B6: the main Process and the CLI | specified (12.4) |
| B7: the split's dependencies; utility.library | the shared files take only what has no `Z`, `EB()` or session; utility and the math libraries are step (b) (most real programs need them: step (c) at the latest) |
| B10: REFRESHWINDOW, NEWSIZE | sent (12.6) |
| B11: borders, the screen's BitMap, GZZ | specified; GZZ refused (12.5, 12.6) |
| B12: keys | specified (12.6) |
| B13: dos's holes, Latin-1 names | the milestone's list (12.4); the rest step (b) |
| B14: flush policy | at most once in 2 ticks from polls (12.5) |
| B16: minor | `MEMF_*` once in bshare.h; timer.device step (b) |

### 12.10 What step (a) leaves for step (b)

Intuition's own gadgets and GadTools' kinds drawn and handled; menus in zdesk's bar (displayd/zdesk change D2);
dragging by the title bar and the depth gadget through zdesk; `EasyRequest`; Amiga-key shortcuts; `IDCMP_MOUSEMOVE`
(`WF_MOTION`), `IDCMP_INTUITICKS`, `IDCMP_REFRESHWINDOW` for simple-refresh programs; fonts other than topaz 8; the
68040/060 FPU stand-ins in user mode; `Assign` and `S:User-Startup`; ZEX2 for the runtime if a second guest's code
copy matters; utility.library and the math libraries in the shared set; the rest of dos (`ExNext`, `ReadArgs`,
`PrintFault`, `CreateDir`, `Rename`, variables, `CON:`/`NIL:`), Latin-1 names as UTF-8; timer.device; ColorMap calls;
GZZ windows; a broker so guests find each other's ports (3.5).

### 12.11 As built (2026-12-07, branch d57guest, FS-UAE)

Built as 12.2-12.8 say, with these details read from the code:
- **Files**: `user/zine/bshare.h`, `bcore.c`, `bmem.c`, `bdraw.c` (moved out of blibs.c, blob.c, bmore.c, bnext.c;
  the blob 146,544 -> 146,612 bytes: the memory list a pointer), `zcf.i` (the stub macro, included by blobs.S and
  gstub.S); `guest.h`, `guest.c`, `gexec.c`, `gdos.c`, `gintui.c`, `gstub.S` (`/lib/zine/guest`, 57,660 bytes, 86 KB
  in memory before the program); `kernel/gfpu.S`; `zine -g` and `-t` in `user/zine.c` (zine 46,316 -> 47,368 bytes:
  its `signal()` for ignoring Ctrl-C while it waits).
- **The kernel** (K1-K3, `SYS_guest`): kernel.bin 243,892 -> 245,228 bytes (+1,336: the switch's tests 90, K2's
  delivery in a cold function of signal.c 330, `guest_call` with the 68060's FPU switch 300, the stack checks 100,
  gfpu.S 172, the address-4 clears before resets); the RAM floppy's RAM disk 640 -> 639 KB, the mount tests' 640 ->
  638 KB (tools/ksize-budget). The scheduler's own check of the process coming in (not only `stack_bad`) accepts a
  guest's regions (found by the test: ghello's second task was killed there). A full 68060 whose FPU AmigaOS left
  off (no 68060.library: AttnFlags without FPU bits) has it switched on at the first `GUEST_ON` (PCR's DFP cleared)
  and the guest's AttnFlags say `AFF_FPU40`.
- **What the canvas shows**: the drawing calls' stubs mark that a window changed (`CFD`, gstub.S) without knowing
  where; the next show sends every window whole, band by band (a 300 x 110 window at 4 planes: 1 band). A finer
  rectangle per call is later work if the measured cost on the real A1200 asks for it.
- **The window's RastPort** starts with `BgPen` = `BACKGROUNDPEN` (the window's background), so `JAM2` text on a fresh
  window looks as on the Workbench; AmigaOS's own is 0, the Workbench's grey, which the desktop's pen 0 is not. (Since
  22.12 both are 0.)
- **Test** (`tools/zine-guest-test.sh`, all three parts passed 2026-12-07): a 19 checks on the stock A1200 with 4 MB
  fast (ghello, gmiss, gwin with three screenshots checked by pixels), m 18 on the 68040 with protection (the same,
  gpoke and gpeek ended with 139), f two FPU guests on the 68060. Memory there with the desktop and gwin open: chip
  1,690 KB and fast 3,050 KB free; gwin's guest 164 KB, zine waiting 66 KB, displayd's canvas copy 16 KB of chip RAM
  (kept for the next window).
- **Found on the way**: in m68k gas `|` starts a comment, so `.long A | B` in a test program silently kept only A
  (the window had no close gadget and IDCMP only CLOSEWINDOW): the test programs add flags with `+`.

## 13. Step (b) (2026-12-07): gadgets, GadTools and menus in the desktop's bar

The plan for step (b) of section 9, built on branch `d57b` from main `4cff994` (steps 0 and (a) merged). Where it
differs from sections 3-9 it wins; section 12 stays as built. *Proposed* until 13.9 says what was built.

### 13.1 What the partner sees

`zine -g /tests/zine/ggad` opens one Amiga window on the desktop holding one gadget of each GadTools kind (a button,
a check box, an integer and a string gadget, a list view, radio buttons (`MX`), a number, a cycle gadget, a palette,
a scroller, a slider, a text) and an Intuition boolean gadget; each one answers a click or typing at once, drawn in the
classic look. The window's menus are in zdesk's bar (the right button anywhere, as on the Workbench, or a click on
the bar), with sub-items, check marks (one toggling, two mutually exclusive), a disabled item, a separator and
Right Amiga shortcuts; a menu item opens an `EasyRequest`. The window is dragged by its title bar and sent back or
front by its depth gadget.

### 13.2 Interface changes (claimed first, docs/claims.md and docs/frozen-interfaces.md)

No kernel change and no new system call: the kernel's size stays the same (CLAUDE.md "Measure").

**D2, the display protocol** (display/proto.h), only growth:
- **The menus' text** (`DPY_MENU`): bytes 1-6 in a title or an item, which no text used before (zdesk drew them as
  boxes), now mean, *before* the label: `MNU_OFF` 1 (disabled: drawn dim, never picked; before a title: the whole menu),
  `MNU_CHECKIT` 2 (the item has a check mark's room), `MNU_CHECKED` 3 (checked; implies 2), `MNU_BAR` 4 (a separator
  line, no label, never picked); *after* the label: `MNU_KEY` 5 then the shortcut's text (drawn at the item's right,
  "RA-Q": Zenix's name for Right Amiga+Q), `MNU_SUB` 6 then a sub-item (the same flags, label and key), as many as
  there are, up to the next `\t` or `\n`. A text without them means what it meant. Its limit grows from `DPY_MENUMAX`
  512 (kept: the first limit's name) to `DPY_MENUBIG` 4096 bytes (an Amiga program has up to 31 menus of 63 items of
  31 sub-items; a typical one's text is 0.5-2 KB); displayd keeps each window's text in memory of the text's own size,
  as now.
- **`EV_MENU`'s `arg`**: the item in its low byte (as now for every item below 256) and the sub-item + 1 in its high
  byte (0: the item itself). `DPY_WM_MENUPICK`'s a[2] carries it unchanged (it allowed 0-0xFFFF already).
- **The grammar** (review 15): `menus := menu {"\n" menu}`, `menu := [1] title {"\t" item}`, `item := {flag} label
  [5 key] {6 {flag} label [5 key]}`, `flag := 1 | 2 | 3 | 4`; a label or key holds no byte below 32 (the runtime
  turns those of a program's labels into blanks). A text over 4096 bytes is cut by the runtime after the last whole
  item that fits, said once on its error output; an older displayd (-EINVAL above 512) gets the text cut at 512 the
  same way (review 5).
- **`DPY_WIN_SET` what `WS_FRAME` 3**, a[2] a part: a press on a frame the client draws itself, only for a
  `WK_GUEST` window that holds the left button (`grab_w` is that window and the button is down; -EINVAL else, and
  for a part other than these; review 1). `FP_TITLE` or `FP_SIZE`: exactly what a press on a server-drawn title bar
  or size corner does (`fpress` set from the pointer now, to the manager as `EV_WM_FRAME`, which answers with
  `DPY_WM_DRAG`; without a manager the server's own drag); the server forgets the client's grab (`grab_w`), so the
  release goes to the drag and never to the client, which forgets its press when the call answers 0 (review 2).
  **`FP_DEPTH` 7** (a part only `WS_FRAME` uses, never sent in `EV_WM_FRAME`): the server itself puts the window to
  the back if it is the front *shown* window of its layer, else to the front; the focus does not change (Intuition's
  rule; review 8).
  *Since 2026-12-27:* the drag runs from where the press was, not from the pointer now, and a call that comes after the
  button was let go is taken too (once a press, until the next one: `gpress`): the whole drag at once, the answer 1, and
  the client has or gets that release, which is not the program's. A slow machine, or a quick hand, lost such drags
  (found by part c's VClock: the pointer had arrived before the guest saw the press).
- **`DPY_WIN_SET` what `WS_FLAGS` 4**, a[2] the window's `WF_*` flags from now on (review 9): `WF_MOTION` as at
  `DPY_WIN_NEW` (`ReportMouse`, `WFLG_REPORTMOUSE` changed by `ModifyIDCMP`), and **`WF_RMB` 2**: the window's
  program takes the right button, so a right press on its inside is not given to the manager (`EV_WM_CLICK` with
  code 2 is not sent; zdesk's menus stay on the bar for that window): `WFLG_RMBTRAP` (review 7). Also allowed in
  `struct dpywin`'s `flags` at `DPY_WIN_NEW`.
- **`EV_MOVED` 11**, to the client of a `WK_GUEST` window whose frame's place changed (a drag, zdesk's keys, a
  workspace): x, y the new place of its top left (review 3). Only guest windows get it, so no older client sees a new
  event.
- **No version bump**: `DPY_VERSION` stays 1. A guest on an older displayd gets -EINVAL for `WS_FRAME`/`WS_FLAGS`
  (no drag, no depth gadget: said once) and the 512-byte cut; zdesk and displayd ship together in one package
  (review 5).

**ZINE's interface files**: none; the guest runtime's own structures are internal.

### 13.3 The runtime's new parts (user/zine/, guest build only unless said)

| File | What |
|---|---|
| `ggad.c` | Intuition's gadgets: the window's gadget list (`AddGadget`, `AddGList`, `RemoveGadget`, `RemoveGList`, `RefreshGadgets`, `RefreshGList`, `OnGadget`, `OffGadget`, `ActivateGadget`, `ModifyProp`, `NewModifyProp`, `WA_Gadgets`, `NewWindow.FirstGadget`), their drawing (`DrawBorder` shared from bnext.c, `DrawImage`, `PrintIText`, `IntuiTextLength`; `GADGHCOMP`/`HBOX`/`HIMAGE`/`HNONE`, `SELECTED`, `DISABLED` ghosted), the positions relative to the window's edges (`GFLG_RELRIGHT`/`RELBOTTOM`/`RELWIDTH`/`RELHEIGHT`), and their input: boolean (`TOGGLESELECT`, `IMMEDIATE` -> `GADGETDOWN`, `RELVERIFY` -> `GADGETUP` when let go over it), proportional (the knob dragged or the container clicked a page, `FOLLOWMOUSE` -> `MOUSEMOVE` with the gadget in `IAddress`), string (activated by a click or `ActivateGadget`; editing keys: the cursor, Backspace, Del, Right Amiga+X clears, Right Amiga+Q undoes, Return/Enter -> `GADGETUP` code 0, Tab/Shift+Tab with `GFLG_TABCYCLE` -> `GADGETUP` code 9 and the next or previous string gadget active; `LONGINT` integers; a click elsewhere ends it without a message) |
| `ggt.c` | GadTools: `CreateContext`, `CreateGadgetA` of the 12 kinds, `FreeGadgets`, `GT_SetGadgetAttrsA`, `GT_GetGadgetAttrsA`, `GT_GetIMsg`, `GT_ReplyIMsg`, `GT_FilterIMsg`, `GT_PostFilterIMsg`, `GT_RefreshWindow`, `GT_BeginRefresh`, `GT_EndRefresh`, `DrawBevelBoxA`, `GetVisualInfoA`, `FreeVisualInfo`, `CreateMenusA`, `LayoutMenusA`, `LayoutMenuItemsA`, `FreeMenus`. Each GadTools gadget is a real `struct Gadget` (`GTYP_GADTOOLS`) with the kind's state behind it; the runtime's input code calls the kind's handler, which draws it and posts the message GadTools would give after `GT_GetIMsg` (`GADGETUP` with `Code` the new state: the check box's, the cycle's index, the slider's level, the scroller's top, the list view's ordinal, the palette's colour; `GADGETDOWN` for `MX`; `MOUSEMOVE` for sliders and scrollers while dragged). So `GT_GetIMsg` is exec's `GetMsg` plus the refresh work. Labels with `GT_Underscore` drawn with the letter underlined; the keyboard choice of a gadget by that letter is step (c). |
| `gmenu.c` | `SetMenuStrip`, `ResetMenuStrip`, `ClearMenuStrip`, `OnMenu`, `OffMenu`, `ItemAddress`: the strip turned into `DPY_MENU`'s text (labels from `ITEMTEXT` IntuiTexts, Latin-1 to UTF-8; an image item as "?"), sent again when a check mark changes; `EV_MENU` -> `IDCMP_MENUPICK` with the `FULLMENUNUM` (`NextSelect` `MENUNULL`: one pick a message), `CHECKIT` items toggled (`MENUTOGGLE`) or set with their `MutualExclude` cleared, as Intuition does before the message; Right Amiga + a key (`EV_KEY` with `GQ_RAMIGA`, the item's `Command` letter without case, `COMMSEQ`) -> the same pick. Menus of a window with `WFLG_RMBTRAP` are still shown in the bar (zdesk owns the right button); `MENUVERIFY` is step (c). |
| `greq.c` | `EasyRequestArgs`, `BuildEasyRequestArgs`, `SysReqHandler`, `FreeSysRequest`, `AutoRequest`: a small Amiga window of its own (the same `WK_GUEST` path) with the body's lines (`RawDoFmt` of the format and the arguments, `\n` between lines), one boolean gadget a choice from `es_GadgetFormat`'s `|`-separated labels; the answer 1, 2, ... and 0 for the rightmost, as the autodoc says; Left Amiga+V and Left Amiga+B as the first and last choice. |
| `gtimer.c` | exec's device calls (`OpenDevice`, `CloseDevice`, `DoIO`, `SendIO`, `CheckIO`, `WaitIO`, `AbortIO`, `CreateIORequest`, `DeleteIORequest`, `CreateExtIO`/`DeleteExtIO` in amiga.lib are the program's own) and `timer.device` (units `MICROHZ`, `VBLANK`, `ECLOCK`, `WAITUNTIL`, `WAITECLOCK`; `TR_ADDREQUEST`, `TR_GETSYSTIME`; `TR_SETSYSTIME` refused with `IOERR_NOCMD`; the base's `AddTime`, `SubTime`, `CmpTime`, `ReadEClock`, `GetSysTime`). Requests wait in one list by due time; the idle wait (12.4) wakes for the earliest; each reply is a `ReplyMsg` to the request's port. Other devices answer `OpenDevice` with `IOERR_OPENFAIL` (-1). |
| `butil.c` (shared) | utility.library's C half moved out of bmore.c unchanged (tags, dates, `Stricmp`, the 64-bit multiplies), built into both. |
| `bmath.c` (shared) | already plain C: built into the guest too, with bfpu.S's FPU wraps (`ZBWRAP`), `zm_fpu` set from the guest's AttnFlags; an FPU guest's registers are kept by K3. |
| `zlibx.i` (shared) | the assembler stubs of utility and the math libraries (`CFM`, `CFT`, `zs_CallHookPkt`, the 32-bit multiplies and divides) moved out of blobs.S into an include file, as zcf.i was. |
| `bargs.c` (shared) | `ReadArgs`, `FreeArgs`, `FindArg`, `StrToLong`, `Fault`, `PrintFault` moved out of bmore.c and bnext.c; their two uses of the session (`Z.ioerr`, `Output()`) become `zs_ioerr()` and `zs_out()` that each build provides. |

The take-over blob must come out the same size within a few bytes (moving is not adding); measured before and after.

**intuition and graphics in gintui.c** (beyond 12.6): `IDCMP_GADGETDOWN`/`GADGETUP`/`MOUSEMOVE`/`MENUPICK`/
`INTUITICKS`/`REFRESHWINDOW`/`CHANGEWINDOW`; `ReportMouse`; `WFLG_REPORTMOUSE` asks the desktop for motion
(`WF_MOTION`) when the window opens; `IDCMP_INTUITICKS` ten times a second to the active window, never while the last
one is unreplied (the idle wait then wakes every 10 ticks, only while such a window is active); the title bar's drag
(`WS_FRAME` `FP_TITLE` on a left press in the title bar outside the gadgets, `WFLG_DRAGBAR`) and the depth gadget
(`FP_DEPTH`, on the release over it); `IDCMP_CHANGEWINDOW` when the window's place changes (`EV_RESIZE` with a new
place, and a `DPY_WIN_INFO` after a drag). `REFRESHWINDOW` for `WFLG_SIMPLE_REFRESH`: as 12.6 (every canvas keeps its
pixels), `BeginRefresh`/`EndRefresh`/`GT_BeginRefresh` nothing more. graphics: `EraseRect`, `SetWriteMask`,
`DrawImage`'s planes (`PlanePick`, `PlaneOnOff`), `BltTemplate` (for check marks and arrows drawn from small
templates), `ScrollRaster` inside the canvas (the list view scrolls with it), `SetRGB4`/`LoadRGB4` on the public
screen ignored, `ObtainBestPenA`/`FindColor` (the nearest of the desktop's colours), `ReleasePen`.

**dos in gdos.c** (review B 13's rest): `ExNext` (a lock's directory read once into a list held by the
`FileInfoBlock`'s private `fib_DiskKey`, freed at the end or at `UnLock`), `ExamineFH`, `ParentDir`, `NameFromLock`
(the Amiga name: the assign's name when the path is under one, else `Zenix:`), `CreateDir`, `Rename`,
`SetProtection` (the owner's bits), `SetComment` (accepted, kept nowhere: said in the note), `Info` (sizes from
`statfs`), `FRead`, `FWrite`, `FGets`, `UnGetC` (one character), `GetVar`/`SetVar`/`DeleteVar` (the `ENV:` folder's
files; `GVF_LOCAL_ONLY` variables in a small list in memory), `MatchPatternNoCase`/`ParsePatternNoCase` and the
cased ones (`#?`, `?`, `#x`, `(a|b)`, `~`, `[a-z]`), `IsFileSystem`, `GetProgramDir`, `GetCurrentDirName`,
`SetCurrentDirName`; `Open` of `NIL:` (`/dev/null`), `*` and `CONSOLE:` (the guest's terminal), `CON:...`/`RAW:...`
(the guest's terminal too: no console window of its own in this step); names with bytes 128-255 are Latin-1 turned
into UTF-8 on the way to Zenix and back in `Examine`/`ExNext`.

### 13.4 Smaller change rectangles

12.11's stubs only said "something changed": every window was sent whole. Now each drawing call adds its own
rectangle to its window's list of changed rectangles: the stubs call a C wrapper that works out the rectangle from
the arguments and the RastPort (the text's box from the font's height and `TextLength`, a line's or a polygon's box,
the fill's rectangle, the whole window for `SetRast`), finds the window from the RastPort's layer, and adds it. Each
window keeps up to 4 rectangles; a fifth is merged into the one it grows least. The show (12.5) sends each rectangle
as its own bands. Drawing into a RastPort that belongs to no window (the program's own BitMap) adds nothing. Gadget
and frame drawing by the runtime adds its exact rectangle the same way.

### 13.5 zdesk and displayd (D2)

- **displayd**: `WS_FRAME` (the button and the grab checked, `fpress` set, the grab dropped), `FP_DEPTH`, `WS_FLAGS`
  with `WF_RMB`, `EV_MOVED`, the menus' limit 4096. About 400 bytes.
- **zdesk**: the menus' text parsed with the new bytes: a check mark (drawn from fills, no font glyph needed), a dim
  disabled item that the highlight skips, a separator line, the shortcut right-aligned, a "»" mark on an item with
  sub-items and a second menu window beside it when the highlight is on that item (the pointer moves into it; the
  keyboard's Right and Left enter and leave it); the sub-menu is a second `WK_BAR` window whose events are put in screen
  coordinates as the menu's are (with the right button held every pointer event comes to the bar's window anyway); up
  to 63 items a menu (Intuition's most), as many as fit on the screen shown, labels cut on a whole UTF-8 character;
  the pick sends the item and the sub-item. About 1.5 KB. zdesk's buffer for the active window's menus grows to 4 KB (bss).

### 13.6 Memory and size (*proposed*, measured at the build)

- The runtime grows from 57,660 bytes by about 30-40 KB (gadgets, GadTools, menus, requesters, timer, the moved
  utility and math libraries, dos) at -Os; it is loaded only by `zine -g`: take-over mode and every other program pay
  nothing. Its data: about 1 KB of state; each gadget's GadTools state 16-60 bytes in the guest's arenas.
- kernel.bin unchanged; zine.blob within a few bytes; displayd +0.3 KB; zdesk +1.5 KB plus 3.5 KB of bss.
- Free memory on the stock A1200 + 4 MB fast with the desktop and ggad open: reported in 13.9 (FS-UAE).

### 13.7 Memory protection

Nothing new: the guest is the same protected process (12.7); displayd reads its menus' text with `SYS_peer` as
before. mmu-test and dpy-mmu-test must pass unchanged, and part `m` of the test runs ggad with protection on.

### 13.8 Tests

- **`ggad`** (ours, tools/tests/zine/ggad.c, **in C**: built with the project's 68k compiler, `-m68020 -Os`,
  its sections linked into one code hunk by tools/mkhunktest.py `-r`, library calls through a small register-loading
  stub with the NDK's names and numbers; no NDK file is used or committed): opens the window of 13.1 and prints one
  line per message (`ggad: up ID CODE`, `ggad: down ID CODE`, `ggad: move ID CODE`, `ggad: menu M I S`, `ggad: string
  TEXT`, `ggad: req N`, `ggad: ticks`, `ggad: change X Y`); at its start it also checks utility (tags, `SDivMod32`,
  dates), the math libraries (mathffp, mathtrans, mathieeedoubbas/trans: a few computations compared), dos
  (`ReadArgs` of its arguments, `ExNext` over a folder of three files, `GetVar`/`SetVar`, `MatchPatternNoCase`) and a
  half-second `timer.device` request, each as one "ok" line.
- **tools/zine-guest-test.sh** grows part `a` (the stock A1200 + 4 MB fast) and `m` (68040, protection): ggad's start
  lines; clicks on the button, the boolean gadget, the check box, the cycle, `MX`, the palette, the list view, the
  scroller's arrow and the slider's container, each answered with the expected `Code`; a click in the string gadget,
  typed text and Return -> `GADGETUP` and the text; the integer gadget's number; the menu opened by a click on its
  title in the bar (a true-size screenshot with the menu open, and one with a sub-menu open), an item and a sub-item
  picked, a check mark toggled and shown in the menu again, a mutual exclusion, Right Amiga+Q -> the same pick as the
  menu's; `EasyRequest` opened from the menu and answered by a click; the window dragged by its title bar (pixels: it
  moved; `CHANGEWINDOW`) and sent behind a terminal by its depth gadget (pixels); `INTUITICKS` counted while active.
  The screenshots checked by pixels as in step (a), and copied true-size to the partner's folder.
- The regression list of the step (a) report, plus `zdesk-test`, `dpy-test`, `dpy-mmu-test` for D2.

### 13.9 The review (2026-12-07), and what was done with each finding

One independent review of 13.1-13.8 (a model of the sonnet class, given the note and the code). Taken into the text
above where marked; the rest:

| Finding | Done |
|---|---|
| 1, 2: `WS_FRAME` after the release starts an endless drag; the client's grab stays | the button and the grab are checked, the grab dropped, the client forgets its press (13.2) |
| 3: no event for a move | `EV_MOVED` 11, only to guest windows (13.2) |
| 4: the bases and tables for the new libraries | guest.c gets a base with a jump table for gadtools, utility, the six math libraries and `timer.device` (a device base: `BeginIO`, `AbortIO` and the base calls), and exec's device calls in its table; `OpenLibrary` finds them by name |
| 5: the limit, older servers, a version | the grammar and the cut at a whole item; no version bump, the fallbacks stated (13.2) |
| 6: 32 items, sub-menus with the right button held | 63 items, cut at the screen; the sub-menu a second window in screen coordinates (13.5) |
| 7: the right button and `RMBTRAP` | `WF_RMB` (13.2) |
| 8: `FP_DEPTH` with hidden windows, focus, `STACK_DEPTH`'s meaning | done by the server on shown windows, the focus kept; `STACK_DEPTH` withdrawn (never used) |
| 9: `ReportMouse` later | `WS_FLAGS` (13.2) |
| 10: timer clock and rules | one clock: the wall time read once at the start plus the 100 Hz ticks since (`IM_Seconds/Micros`, `GetSysTime`, `TR_GETSYSTIME`, `WAITUNTIL` all from it; 10 ms resolution; the system time by the E-clock since 23.35); `ReadEClock` from `hrtime` widened to 64 bits at every look (the runtime looks at least each idle wake, far under its 1.7-hour wrap); `CmpTime`'s sign as the autodoc's (+1 when dest is less); `CheckIO`, `AbortIO` (`IOERR_ABORTED` -2, the request replied), `WaitIO` taking the reply off its port; due requests are replied also from `GetMsg`, `SetSignal` and `CheckIO` (a polling program); the E-clock frequency stays PAL's (709,379) on every machine in this step (said) |
| 11: `EasyRequest` modal | while a requester is open the guest's other windows' input is dropped; it is centred on its window, the pump and the other windows' showing run on; `-1` when it cannot open; `SysReqHandler` answers -2 while there is no answer yet |
| 12: GadTools' and menus' details | sliders and scrollers: `GADGETDOWN` only with `GA_Immediate`, `GADGETUP` only with `GA_RelVerify`, `MOUSEMOVE` only when the level changes, codes as signed words; the cycle's Shift+click goes back; `CHECKIT` without `MENUTOGGLE` only sets; a shortcut that picks is not also given as a key; a disabled item's shortcut does nothing; a menu closed without a pick gives no `MENUNULL` message (the bar does not say; step (c) if a program needs it); one pick a message |
| 13: resize, missing calls, clipping | `WS_FRAME` `FP_SIZE` for the size gadget; `MoveWindow`, `WindowToFront`/`Back`, `SetPointer`/`ClearPointer` (accepted, the desktop's pointer kept), `AllocRemember`/`FreeRemember`, `TextExtent`, `GetRGB4`, `GetBitMapAttr` added; gadget text cut to its gadget's box; BOOPSI, `ClipBlit`, the blits, `Area*` stay steps (c)/(e) as section 9 says |
| 14: rectangles too small, unwrapped calls, the cost | the text's rectangle includes the font's whole height, the style's extra pixel and its background; anything drawn without a wrapper (a program's own RastPort on the window's BitMap) still marks the whole window (`gx_drawn` stays); the number of requests against one box is measured (13.10) |
| 15: grammar, labels with control bytes, a resend under an open menu | the grammar (13.2); labels cleaned; the text is sent again only after a pick (the menu is closed then) |
| 16: the moved code | `zs_ioerr` sets the running process's `pr_Result2` in the guest; the take-over build reaches its session's fields directly (no call, measured); `ZBWRAP` on the guest's link, `zm_fpu` from its AttnFlags; part `f` runs the math libraries on the 68060 |
| 17, 18: cost, MMU | `INTUITICKS` wakes only while an active window asks for them; part `m` runs ggad with a menu text over one page |
| 19: tests | added where they test this step's code: the quick title drag (no endless drag), depth with the focus kept, `RMBTRAP`, a slider's message counts, the math on 020 and 060, the timer's `CmpTime`/abort; older-server combinations are not tested (they ship together) |

### 13.10 As built (2026-12-07, branch d57b, FS-UAE)

Built as 13.2-13.8 say, with these details read from the code:
- **Files**: `user/zine/ggad.c` (Intuition's gadgets), `ggt.c` (GadTools), `gmenu.c`, `greq.c`, `gtimer.c`; the
  shared `butil.c`, `bargs.c` (with `-DZINE_BLOB` the take-over build reaches its session's fields directly: no
  call), `zlibx.i`, `bmath.c` (now built in both), `DrawBorder` moved to `bdraw.c`; `zcf.i`'s stub takes up to nine
  registers (`NewModifyProp`); the stubs and LVO tables were generated from the NDK 3.2's `.fd` files (names and
  numbers). The guest links bfpu.S's FPU wraps (`ZBWRAP`).
- **displayd**: `FP_DEPTH` is decided by the stacking order recorded at the press (`gfront`): zdesk raises a clicked
  window meanwhile, so the order at the time of `WS_FRAME` would always say "front". `EV_MOVED` is also sent after a
  lifted (hardware) drag, which ends without `win_place`.
- **The depth gadget acts at the press** (the server needs the button held), not at the release as Intuition's.
- **The runtime's own RastPort** for gadgets and requesters lives in the guest's arenas: the shared drawing code
  (`DrawBorder`) checks with `TypeOfMem` that its RastPort is guest memory.
- **GadTools' `MX_KIND`**: the Gadget covers all its choices (ng_Height is one choice's height).
- **zdesk** logs `sub-menu drawn` and `sub highlight N` with `-v` (the tests wait on them).
- **Sizes** (built 2026-12-07): kernel.bin 245,228 bytes, the same as step (a) (no kernel change); zine.blob 146,612
  -> 146,736 bytes (+124: the moved code's alignment and two inlining changes); `/lib/zine/guest` 57,976 -> 124,408
  bytes (+66 KB: GadTools 11 KB, Intuition's gadgets 7 KB, the math libraries 10 KB plus libgcc's soft float, dos's
  rest 6 KB, menus, requesters and timer 6 KB, the stubs 3 KB; more than 13.6's 30-40 KB, and loaded only by
  `zine -g`); displayd 100,732 -> 101,736 bytes (+1,004); zdesk 46,596 -> 49,472 bytes (+2,876, more than 13.5's 1.5 KB:
  the sub-menu window and the item parser).
- **Memory** on the stock A1200 with 4 MB fast, the desktop and ggad open: chip 1,655 KB and fast 2,985 KB free (gwin
  in step (a): 1,690 and 3,050); ggad's guest 258 KB, `zine` waiting beside it 66 KB.
- **Found by the tests**: graphics' base had 150 slots while `FindColor` is at -1008: its jump table was written
  before the base's memory, over the dos base before it, and dos calls jumped into garbage on some runs; the bases
  now cover their tables (graphics 180 slots) and `base_new` refuses a vector outside its table. ggad, built for
  the 68020 alone, used a 64-bit `mulu.l` the 68060 lacks (gcc's division by a constant): it is built for 68020-60 and
  checked like the runtime.
- **Tests**: see 13.12.

### 13.11 The review of the code (2026-12-07), and what was done

One independent review of the diff (a model of the sonnet class, given the diff and the code). It checked every new
LVO and stub register list against the NDK's `.fd` files (all right but `AutoRequest`'s unused size arguments) and
found the shared-code moves line-for-line. Its findings:

| Finding | Done |
|---|---|
| 1: `fib_FileName` written with a length byte | a 0-ended name as the NDK says; ggad checks a name exactly |
| 2: `UNIT_ECLOCK` treated as E-clock counts | kept: the RKRM Devices manual says the E-clock units' values are compared against the E-clock; a high long now counts (2^32 / 7,094 ticks) instead of meaning "never" |
| 3: `gx_modal` left pointing at a closed requester | restored only by the requester that set it; cleared when its window closes |
| 4: `#?` failed on names of 64 characters or more | the depth limit counts nesting only; ggad matches a 72-character name |
| 5: a string gadget's cursor past the text's end | clamped, the buffer 0-ended at MaxChars before editing |
| 6: Examine then SetProtection made files executable | a file's x bit is kept by SetProtection |
| 7: SetVar without flags wrote ENV: | local by default (the autodoc), ENV: only with `GVF_GLOBAL_ONLY`; the local table's limit said once |
| 8: NameFromLock answered UTF-8 | turned into Latin-1 as `Examine` does |
| 9: Right Amiga + a key without a character matched by its raw code | only characters |
| 10: a stray SELECTUP after the depth gadget or a string gadget's activation | the release of a press the runtime took is not given to the program |
| 11: GetVar truncates without an error | left: AmigaDOS's `GVF_LONG_VAR`/buffer-overflow rule is step (c) |
| 12-17: GadTools: a label drawn twice with `NG_HIGHLABEL`; `GTBB_Recessed, FALSE`; NUMBER_KIND in 16 bits; `GTTX_CopyText`; an MX divide by zero; active choices unchecked | all fixed |
| 18-21: undo buffer overflow; an endless gadget list; a requester's labels freed with the wrong size; a requester of 600 lines | bounded, capped at 512 gadgets, the size kept, 20 lines |
| 22: `NM_COMMANDSTRING` taken as a shortcut; orphan menu items leaked | no shortcut from a command string; orphans freed |
| 23-24: a sub-menu taller or wider than the screen | cut to the screen as the menus are |
| 25: `EV_MOVED` missing when a style or screen change moves a window | sent there too |
| 26: `WS_FLAGS` replaced every flag | only `WF_MOTION` and `WF_RMB` change |
| 27: the trace blob's stubs did not depend on zcf.i/zlibx.i | the dependency added |
| 28: the E-clock's wrap watched only after the clock was read once | watched once `ReadEClock` or an E-clock unit was used |
| 29-32: ExNext re-reads the folder; `'` in ParsePattern; a level text past its room; IntuiText fonts | ExNext's rescans left (folders are small; a list is step (c)); the level text cut; the rest as they are |
| 33: the FPU check proved only the answers | with `ZINE_GDEBUG` the runtime says "the math libraries on the FPU"; part f checks it |
| 34-37: weak test checks | the dos check matches cased and grouped patterns and an exact name; the slider drag waits for its own level; the sub-menu and the check marks checked by pixels |

### 13.12 Tests (2026-12-07, FS-UAE, `tools/check.sh` fast mode)

`tools/zine-guest-test.sh` all four parts passed, 89 checks: a (step (a)'s ghello, gmiss now stopped at
`OpenScreen`, gwin), b (ggad on the stock A1200 with 4 MB fast: 30 checks of 13.8 with the screenshots of the gadgets,
the sub-menu, the check marks, the requester and the depth gadget checked by pixels), m (all of it on the 68040 with
protection, gpoke and gpeek ended), f (two FPU guests; the math libraries through the 68060's FPU). The regression
list passed: zine-test, zine-emu-test, zine-input-test, mmu-test, dpy-test, dpy-mmu-test, zdesk-test, mouse-test,
screenprefs-test, card-test, mounttest, zup-host-test, zpkg-test.

*13.1-13.8 written 2026-12-07 from main `4cff994` (the code read there), the RKRM autodocs (intuition, gadtools,
timer.device, utility, the math libraries, dos) and the NDK 3.2's names and numbers; nothing of AmigaOS's code.*

## 14. Step (c) (2026-12-07): real Aminet programs beside Zenix programs

The plan for step (c) of section 9, built on branch `d57-stepc` from main `82a1cc0` (steps 0, (a) and (b) merged).
Where it differs from sections 3-9 it wins; sections 12 and 13 stay as built. *Proposed* until 14.10 says what was
built. The order of work is driven by the guest's stop line, as section 9 says: each program was run first, and the
first calls it stopped at are in 14.1.

### 14.1 The programs, their licences, and where they stop today

Fetched by the test at test time into a cache outside the repository (`tools/aminet-fetch.sh`: the Aminet path and
the archive's SHA-256, unpacked by Zenix's own `unlha` built for the PC) and put on the test disk's `/tests/aminet`;
never committed. Each licence was read from the archive's readme and documents before use (2026-12-07):

| Program | Aminet | What it is | Licence (its own words) | Stops today at |
|---|---|---|---|---|
| **VClock 1.9a** (Tobias Ferber) | `util/time/vclock-1.9a.lha` | a resizable seven-segment clock in a `GIMMEZEROZERO` window, `timer.device`, graphics' `Area` calls, a menu built by hand, tooltypes when started from its icon (`wbmain`) | readme: "VCLOCK and source is in the PUBLIC DOMAIN. I claim no copyright at all." | intuition `GetScreenData`; then the GZZ window |
| **Lister 1.0** (D. Keletsekis) | `text/show/Lister.lha` | a text viewer: one GadTools `LISTVIEW_KIND` gadget, `ReadArgs`, tooltypes, an ASL requester when no file is named | Lister.doc: "You may use Lister and distribute it free of charge, to anyone who will have it ... for ever" (FreeWare) | `OpenLibrary("icon.library")` answered 0: it quits |
| **Calci 2.0** (W. Breyha) | `misc/math/Calci.lha` | a keyboard calculator for coders (four bases), a window sized to the default font, `console.device` for keys, detaches from the shell | readme: "public domain. source included"; its doc: freely distributable when no money is made and its files go together (we never distribute it) | exec `AllocEntry` (the detach) |

Candidates looked at and left: HexCalc (Fish; its README calls it public domain but the program says "Rights
Reserved"), 4Calc (no licence stated), IntuiCalc (freeware "all rights reserved", needs mtool.library), TextSee (no
licence stated), CType (freely redistributable but a `RAW:` console reader, no window), Many (no licence stated,
needs nofrag and powerpacker), Most (giftware: a fine later candidate, but locale, ASL, AppIcons and a process per
text). **The calculator is Calci, the text viewer Lister**, VClock first (the task's first target).

### 14.2 Interface changes (claimed first, docs/claims.md and docs/frozen-interfaces.md)

No kernel change, no new system call: kernel.bin stays as it is.

- **`DPY_WIN_SET` what `WS_PLACE` 5**, a[2] `x << 16 | y`: the frame's wanted top left (`MoveWindow`,
  `ChangeWindowBox`, `ZipWindow`'s place), x and y signed 16-bit; a[3] `w << 16 | h` the inside's wanted size, 0 the
  present one (one request for both, review 6). With a window manager the server sends it `EV_WM_SIZE` with that place and
  the window's present inside, as for `WS_SIZE` (zdesk already answers `EV_WM_SIZE` with `DPY_WM_PLACE` at the place
  given, so zdesk needs no change); without one the server places it. The client of a `WK_GUEST` window gets
  `EV_MOVED` as after a drag. Only for `WK_GUEST` windows (-EINVAL else).
- **`DPY_WIN_SET` what `WS_STACK` 6**, a[2] 0 to the front, 1 to the back of its layer (`WindowToFront`,
  `WindowToBack`, `MoveWindowInFrontOf` as front): done by the server as `FP_DEPTH` is, the focus kept (Intuition's
  rule: depth arrangement does not activate). Only for `WK_GUEST` windows (-EINVAL else).
- **`zine -w PROGRAM [FILE...]`**: the guest started as Workbench starts a tool: no CLI, a `WBStartup` message on its
  process's port with the program and each FILE as `WBArg`s (a lock on the folder, the name), the tool's own `.info`
  read for its stack size. The desktop will start Amiga icons this way at step (d). A command option, in zine's
  manual page; nothing numbered.
- **`/lib/zine/libs/`**: the runtime's own libraries loaded on demand (14.4). Internal (the runtime and its libraries
  ship in one package and are replaced together), not frozen.

### 14.3 Drawing through layers: GZZ windows and clip regions

Today every graphics call draws straight into the canvas with the window's (0, 0) at the frame's corner, clipped only
by the BitMap. Step (c) adds AmigaOS's layer rules where a program can see them:
- **A clip and an origin in bdraw.c** (shared): each drawing primitive (the text's runs, the fill, the pixel, the line,
  `ReadPixel`) takes its coordinates through an origin (dx, dy) and clips to one rectangle `zd_clip`, both set from
  the RastPort's layer. **The take-over build** (`ZINE_BLOB`) compiles the clip as the BitMap's bounds and the origin
  as 0, the code it has today: the blob's size is measured before and after and must stay within a few bytes; its
  speed is the same instructions.
- **The guest's layers** (`glayer.c`): a window's RastPort has its own `Layer` whose `bounds` are in the canvas's
  coordinates. A normal window: one layer, the whole window. A **`WFLG_GIMMEZEROZERO`** window: two, as Intuition
  makes them: the border layer (`Window.BorderRPort`, the whole window: the runtime draws the frame and the gadgets
  there) and the inner layer (`Window.RPort`, the inside: its (0, 0) the inside's top left, clipped to it);
  `GZZMouseX/Y`, `GZZWidth/Height` set; `IDCMP` mouse coordinates stay the window's, as the autodocs say.
- **Clip regions**: graphics' `NewRegion`, `DisposeRegion`, `ClearRegion`, `OrRectRegion`, `AndRectRegion`,
  `XorRectRegion`, `ClearRectRegion`, `OrRegionRegion`, `AndRegionRegion`, `XorRegionRegion`, `DisposeRegion`, with
  the NDK's `Region` and `RegionRectangle` (each rectangle relative to the region's bounds); the runtime keeps them as
  lists of disjoint rectangles. **`layers.library`**, a small built-in base: `InstallClipRegion` (the old one back),
  `LockLayer`, `UnlockLayer`, `LockLayerInfo`, `UnlockLayerInfo`, `LockLayerRom`/`UnlockLayerRom` in graphics
  (counters: only the guest's own tasks contend). A drawing call on a layer with a clip region runs once per
  rectangle of the region that meets the layer (the text's and the line's pen position put back between runs, left
  where the last one ends). `BeginRefresh`/`EndRefresh` stay as they are (every canvas is smart refresh).
- **What is drawn without a wrapper** (a CFD stub) goes through the same primitives, so it gets the layer's origin
  and its bounds; only a clip region's inner shape is missed there, and the wrappers of 13.4 cover every drawing call
  a program reaches.

### 14.4 Libraries loaded on demand (the partner's "modular, load on demand")

The runtime is 124 KB and every guest pays for all of it. Libraries that few programs open are **our own Amiga
libraries in files**, `/lib/zine/libs/NAME.library`, loaded only when a program opens them, exactly as a third-party
disk library is loaded (6.1): `LoadSeg`, its `RomTag`, `InitResident` (auto-init: `MakeLibrary` from its table,
`InitStruct`, its init code), then its `Open` vector. So one path serves our on-demand libraries now and the
native ones (`LIBS:` in the prefix, step (d)'s reqtools) later.
- **The loader**: `InitStruct`, `MakeFunctions`, `MakeLibrary`, `AddLibrary`, `InitResident` and the RomTag search are
  moved out of blibload.c into a shared `bres.c` (unchanged in behaviour; the blob measured before and after) and used
  by the guest's `OpenLibrary`: the built-in bases first, then `/lib/zine/libs/NAME` (ours), then `LIBS:NAME` (the
  prefix's, native), each found library added to the runtime's list (`gx_lib_add`) so a missing call in it is named.
  `CloseLibrary` calls the library's `Close` vector; its `Expunge` is called when the guest ends (nothing is unloaded
  while it runs: libraries are small and programs reopen them).
- **How ours are built**: C, compiled for 68020-60 at -Os, freestanding (no libz, no Zenix call: an Amiga library
  calls only exec and dos through their bases, as any disk library does), one code hunk by tools/mkhunktest.py `-r`
  (ggad's way); its functions behind the `CF` stubs of zcf.i (registers onto the C stack); its exec and dos calls
  through small inline register-loading calls with the NDK's offsets (`zlib.h`). A slot whose vector is 0 in our
  table becomes the runtime's missing-call stop when the runtime loads one of **its own** libraries.
- **`icon.library`** (`user/zine/libs/icon.c`): `GetDiskObject`, `GetDiskObjectNew` (a default when there is no
  `.info`), `FreeDiskObject`, `FindToolType`, `MatchToolValue`, `GetDefDiskObject`, `BumpRevision`; `PutDiskObject` and
  `DeleteDiskObject` stop as missing calls (no chosen program writes icons). The file format: the 78-byte `DiskObject`
  (`WB_DISKMAGIC` 0xE310, version 1) with its `Gadget`, then the `DrawerData` (56 bytes) when `do_DrawerData` is set,
  the render `Image` (20 bytes and its planes) and the select image when `GFLG_GADGHIMAGE`, the default tool, the tool
  types (their count as `(n + 1) x 4`, then each string as a length and its bytes), the tool window, and the 6 bytes of
  `DrawerData2` when the gadget's `UserData` is 1. Every length is checked against the file's end (a damaged icon is
  refused: 0 and `IoErr` `ERROR_OBJECT_WRONG_TYPE`). The layout was checked on VClock's and Lister's own icons: each
  parses to its last byte. The images are kept (a program may draw its icon).
- **`locale.library`** (`libs/locale.c`) with built-in English strings: `OpenLocale` (the built-in English locale: its
  `Locale` structure with the NDK's fields, the date format "%A %e-%b-%y"-style strings of the English defaults, the
  decimal point "."), `CloseLocale`, `OpenCatalogA` (no catalogs in this step: 0, so the program uses its built-in
  strings, as AmigaOS does for English), `CloseCatalog`, `GetCatalogStr` (the default string given), `GetLocaleStr`
  (days, months, "Yes"/"No"... the English ones), `FormatDate`, `FormatString` (RawDoFmt's rules through a hook),
  `ConvToLower`, `ConvToUpper`, `IsAlpha` and the other `Is*` (Latin-1), `StrnCmp`, `ParseDate` (the English formats).
- **`diskfont.library`** (`libs/diskfont.c`): `OpenDiskFont` and `AvailFonts` on `FONTS:` (the prefix's `Fonts` folder
  and Zenix's `/usr/share/fonts/amiga`, a two-folder assign), each `.font` and font file checked by the desktop's
  reader `display/server/amifont.c` (plain C: compiled into the library as it is) before `LoadSeg`, its `TextFont` put
  on graphics' list with `AddFont`; `OpenFont` (built in) finds a font already in memory, as on AmigaOS. graphics
  gains `AddFont`, `RemFont`; a window's `IFont` and `SetFont` follow. ZINE's take-over `bfont.c` stays as it is (it
  reads the in-memory volume; sharing its middle is later work).
- **The cost**: the runtime grows only by the loader and the stubs (about 1.5 KB); each library costs a guest only when
  opened (icon about 2-3 KB, locale 2-3 KB, diskfont 4-5 KB with the reader).

### 14.5 graphics, intuition, exec and dos

- **graphics** (`garea.c` new, the rest in gintui.c): `InitArea`, `AreaMove`, `AreaDraw`, `AreaEnd` (the polygons
  collected in the program's `AreaInfo` vector table as AmigaOS keeps them, then filled by scanlines with the even-odd
  rule, `FgPen`, the `AreaPtrn` when set; the outline in `AOlPen` when the RastPort's `AREAOUTLINE` flag is set, as
  `SetOPen` sets it), `AreaEllipse`, `DrawEllipse`, `InitTmpRas` (accepted: our fill needs no TmpRas), `AllocRaster`,
  `FreeRaster` (chip memory as the autodoc says), `SetOutlinePen`, `BltTemplate`, `BltBitMap`, `BltBitMapRastPort`,
  `ClipBlit` (minterms `0xC0` copy and the common others: `0x30` inverted, `0x50` invert destination, `0x60`, `0x80`,
  `0xE0`/`0xEE` or; others stop as "needs the blitter's minterm N" said once and treated as copy), `BltClear`,
  `ScrollRaster` (and `ScrollRasterBF`), `SetRast` through the layer, `Flood` (mode 1, the colour rule).
- **intuition**: `GetScreenData` (a copy of the public screen's structure, the size asked), `MoveWindow`,
  `ChangeWindowBox`'s place, `ZipWindow` (as a size change), `WindowToFront`, `WindowToBack`, `MoveWindowInFrontOf`
  (14.2's `WS_PLACE` and `WS_STACK`), `ScreenToFront`/`Back` of the public screen (accepted, nothing), and whatever
  Lister and Calci are found to call; `IntuitionBase` gets `FirstScreen`/`ActiveScreen` (the public screen) and
  `ActiveWindow`, which programs read directly (Calci walks the screen list).
- **The Workbench start** (`zine -w`, 14.2): the main Process without a CLI (`pr_CLI` 0), the `WBStartup` message
  (`sm_Process` the main process's port, `sm_Segment`, `sm_NumArgs`, `sm_ToolWindow` 0, `sm_ArgList`: `WBArg`s of a
  lock on the folder and the name) put on `pr_MsgPort` before the program runs; the program's startup code gets it and
  replies it at its end (after `Forbid`), and the runtime checks that it came back. The stack size from the tool's icon
  (`do_StackSize`, at least the main task's 32 KB of 12.4).
- **exec**: `AllocEntry`, `FreeEntry`, and what the programs call next (`CreateProc`, the detach of Calci, if it is
  reached).
- **dos**: `GetVar`'s `GVF_LONG_VAR`/buffer rule (13.11 finding 11: a value longer than the buffer is cut, the buffer
  0-ended, `IoErr` `ERROR_LINE_TOO_LONG` and the cut length returned, as the autodoc says); `ExNext` from the list read
  at `Examine` (13.11 finding 29: no rescan; the list freed at the last entry, at `UnLock`, or at another `Examine`
  with the same FileInfoBlock); **`Assign`**: `AssignLock`, `AssignLate`, `AssignPath`, `AssignAdd`, `RemAssignList`,
  `GetDeviceProc`/`FreeDeviceProc` as far as names go (the guest's assign table of 12.4, changed for this run only).
- **console.device** for Calci (if reached): `OpenDevice("console.device", -1)` for `RawKeyConvert` only (the desktop's
  keymap as `MapRawKey`, keymap.library's `MapRawKey`/`MapANSI` built in from the same table).

### 14.6 Left as they are, and why

- **GadTools' underscore keys**: the RKRM (Libraries, GadTools, "Implementing a Gadget's Keyboard Equivalent
  Behaviour") says GadTools itself does not act on them: the program does. Step (b) draws the underscore; nothing is
  missing.
- **The 10 Hz tick**: `IDCMP_INTUITICKS` exists since 13.3 (ten a second to the active window that asks); nothing new.
- **`MENUVERIFY` and a `MENUNULL` pick**: they need zdesk to ask the program before a menu opens and to say when one
  closed without a pick (a round trip through the display server). None of the three programs uses them; left for
  step (d) with the menus' other refinements.

### 14.7 Memory, size and protection

- kernel.bin unchanged; zdesk unchanged; displayd grows by `WS_PLACE`/`WS_STACK` (about 150 bytes); zine by `-w`
  (about 200 bytes); the take-over blob within a few bytes (the moves of 14.3/14.4). The guest runtime grows by the
  layers, the clip, the regions, `Area` and the blits, the Workbench start and the loader: about 10-14 KB at -Os. The
  libraries of 14.4 are files of their own, paid for only when opened.
- With a guest running VClock on the stock A1200 + 4 MB fast: VClock's `AllocRaster` of a full screen (640 x 256 /
  8 = 20 KB of chip RAM, its TmpRas) is the largest new cost; reported in 14.10.
- Memory protection: nothing new (the guest is the same protected process; displayd reads nothing more of it);
  part `m` runs VClock and the graphics test on the 68040 with protection on.

### 14.8 Tests

- **`ggfx`** (ours, in C like ggad, 13.8): a GZZ window; each new graphics call drawn and read back with `ReadPixel`
  (an `Area` polygon and an ellipse filled with its outline, `BltTemplate`, `BltBitMapRastPort`, `ClipBlit`,
  `ScrollRaster`, a clip region with two rectangles: drawing outside them leaves the pixels alone, the GZZ origin and
  clip); `GetScreenData`; `MoveWindow`/`WindowToFront` (`CHANGEWINDOW` at the new place); icon.library on its own
  `.info` (tooltypes found and matched), locale (`GetLocaleStr`, `FormatDate`, `OpenCatalogA` 0, `GetCatalogStr` the
  default); dos (`Assign` then a file through it, `GetVar` with `GVF_LONG_VAR` cut, `ExNext` over 40 files without a
  rescan: it counts the folder reads with `ZINE_GDEBUG`); `OpenDiskFont` of a desktop font, text drawn in it; one line
  per check, as ggad's.
- **`tools/zine-guest-test.sh` part `c`** (the stock A1200 + 4 MB fast): VClock from the shell on the desktop beside a
  terminal: its window, the digits drawn (pixels of the set and unset segments' pens), the seconds changing between
  two screenshots, the size gadget dragged (the digits drawn again bigger: pixels), Right Amiga+Q (its menu's Quit) ends
  it with status 0; `zine -w` VClock: the tooltypes of its icon taken (`ZINE_GDEBUG`'s line of the window's place and
  size: 0,15 as its icon says), closed by its close gadget; Lister on a text file: its list view shows the lines, the
  scroller's arrow scrolls (pixels), its close gadget ends it; Calci if reached: keys typed, the result's pixels;
  `ggfx`'s lines; free memory and `ps` with VClock open. True-size screenshots of each program beside a Zenix terminal
  copied to the partner's folder (as 13.8).
- **Part `m`**: ggfx and VClock on the 68040 with protection. **The regression list** of step (b), plus `zine-test`
  for the moves out of the blob.

### 14.9 The review (2026-12-07), and what was done with each finding

One independent review of 14.1-14.8 (a model of the sonnet class, given the note, the code and the programs' sources;
2026-12-07). Taken into the text above where marked; the rest:

| Finding | Done |
|---|---|
| 1: the plan builds what none of the three programs calls (locale, diskfont, Assign, Flood, regions, minterms); the order should follow the stop line | **the order changes**: first what VClock, Lister and Calci stop at (the stop line, one program after the other); then, as the budget allows, the rest of the task's list in this order: regions (already written with the layers), `Assign`, `GetVar`'s rule, `ExNext`, locale, diskfont. What is not reached is listed for step (d) in 14.10 |
| 2: Lister opens asl.library | a file name is given in the test; if Lister stops without asl, a minimal `asl.library` (`AllocAslRequest`, `AslRequest` answering "cancelled", `FreeAslRequest`) is added and said |
| 3: Calci opens its window with `WA_CustomScreen` on `IntuitionBase->ActiveScreen` | `CUSTOMSCREEN`/`WA_CustomScreen` accepted when the screen is the public screen; refused for others as now |
| 4: `ggfx`'s check by `ReadPixel` is circular | ggfx reads its window's canvas planes directly (`RPort->BitMap`'s planes at the canvas's coordinates) and draws partly outside the inner layer |
| 5: Calci's detach and a process whose main task ends | the guest lives until its last task ends (a detached task keeps it); `zine -g` waits for it, said in zine's manual page |
| 6: `ChangeWindowBox` as two requests would race (the size's request carries the old place) | `WS_PLACE`'s a[3] carries the size too (`w << 16 | h` of the inside, 0: the present one): one request, one `EV_WM_SIZE` (the frozen entry says so) |
| 7: `WS_PLACE`'s signs, the snap and the clamp | x and y as signed 16-bit; the test accepts the place the window manager chose (snapped, below the bar); `EV_MOVED` already comes from `win_place` |
| 8: `InitTmpRas` returns its TmpRas; Area's rules | `InitTmpRas` fills `RasPtr` and `Size` and returns the TmpRas; `AreaEnd` answers -1 without a TmpRas; `AreaDraw`/`AreaMove` -1 when the table is full; `AreaMove` closes the polygon before; `AreaEnd` fills every polygon in one even-odd pass and empties the table |
| 9: `AllocRaster` of chip memory is VClock's largest cost | any memory (fast first): the guest's blits and fills are the CPU's, nothing needs chip RAM for a raster; said in the notes |
| 10: GZZ touches the dirty rectangles, both layers on a resize, `WLayer` | the wrappers add the layer's place; `canvas()` sets both layers; `WLayer` and `RPort->Layer` are the inner layer for GZZ, `BorderRPort`'s the outer (the RKRM: "the RastPort for the outer layer") |
| 11: Calci reads screens and windows directly | the public screen gets `Title` (non-0), `Font` (a TextAttr), `FirstWindow`/`NextWindow` kept as windows open and close, and `GetScreenData` copies at most the size asked |
| 12: moving the loader into bres.c risks the blob | the blob's file is left alone; the guest gets its own small loader (MakeLibrary, InitResident) and a register-loading call of a library's vectors |
| 13: the icon format | images read when `GadgetRender`/`SelectRender` are set; `DrawerData2` only for drawers; a tail after the classic data (OS 3.5's IFF) ignored; `do_StackSize` capped (at most 1 MB, at least 32 KB) |
| 14: the WBStartup handshake | a real reply port, the reply waited for after the program ends; `CurrentDir` the first `WBArg`'s lock; `Output()` 0 without a CLI is handled |
| 15: clipped `Text` and `Draw` | the pen ends at start + `TextLength` and at the line's end, drawn or not |
| 16: a missing cache | part `c` says `SKIP` and fails nothing it could not run, never `PASS` |
| 17: console.device | `RawKeyConvert` on unit -1 only; input.device's `IND_WRITEEVENT` (Calci's "send to editor") stops as a missing call |

### 14.10 As built (2026-12-07, branch d57-stepc, FS-UAE)

Built as 14.2-14.8 and 14.9's answers say, with these details read from the code:
- **The three programs run** on the stock A1200 with 4 MB fast beside a Zenix terminal: VClock from the shell (its
  GZZ window, the seven-segment digits by `AreaMove`/`AreaDraw`/`AreaEnd` with the outline pen, the seconds from
  timer.device, the size gadget making the digits bigger, its menu's Quit by Right Amiga+Q) and from the Workbench
  (`zine -w`: icon.library loaded on demand, the icon's tool types X=0 Y=15 WIDTH=300 HEIGHT=47 taken, the WBStartup
  message replied); Lister on a long text (its GadTools list view, `ReadArgs`; asl.library is opened and missing, and
  Lister goes on without its file requester when a file is named); Calci (it detaches: the shell's prompt comes back,
  the program lives on; keys through `RawKeyConvert`: 12 + 3 = shows what typing 15 shows).
- **Files**: `user/zine/glayer.c` (zd_clip from a RastPort's layer, the regions, layers.library's base), `garea.c`
  (the area table, the even-odd scanline fill of every polygon at once, ellipses as polygons of 16-128 points from a
  quarter-wave table, BltTemplate, a CPU blit with any minterm and a byte copy for 0xC0 at the same bit offset,
  ScrollRaster, BltClear, AllocRaster in any memory), `bres.c` (InitStruct, MakeFunctions, MakeLibrary, AddLibrary,
  InitResident and the RomTag search moved out of blibload.c), `bkeys.c` (the USA keymap, RawKeyConvert, MapANSI moved
  out of binput.c; the guest asks first the desktop's characters of the last 16 keys it saw), `libs/zlib.i`,
  `zlib.h`, `zlibc.c`, `libs.ld`, `icon.c`/`icon.S`, `locale.c`/`locale.S`; `tools/aminet-fetch.sh`,
  `tools/tests/zine/ggfx.c`; `dpy-test.py` gained `differ`, `samerect`, `colours` and `truesize`.
- **The take-over blob**: bdraw.c's clip and origin are inside `#ifndef ZINE_BLOB`; the blob's bdraw object
  disassembles to the same instructions before and after. The moves of bres.c and bkeys.c: zine.blob 146,736 -> 146,700
  bytes (-36).
- **The Workbench start**: `/lib/zine/guest -w`; the reply port is the runtime's; after the program ends the runtime
  looks for the reply and says once if there was none. `zine` passes its pid (`--zine PID`): a guest whose main task
  ends while another task lives sends it SIGUSR1, and zine ends with status 0 (the program's own status is not known
  then).
- **The detach** keeps the guest until its last task ends; a task waiting for ever keeps it for ever, as on AmigaOS (not a
  library's own helper: 23.49).
- **`$ZINE_GPROBE`** (a test aid, said in the code): a missing call is named and answers 0, and a library guest mode
  does not have opens as a base of missing calls, so one run lists what a program needs.
- **IntuitionBase** gets `FirstScreen`/`ActiveScreen` at the first `OpenLibrary("intuition.library")` (quietly without
  a desktop), `ActiveWindow` from the focus, and the public screen's `FirstWindow` list.
- **Left for step (d)**: diskfont and fonts other than topaz 8 (bfont.c reads take-over's in-memory volume; sharing it
  needs its file and folder access behind a hook, about 7 KB as a built-in, or a library of its own: no chosen program
  needs it), `MENUVERIFY` and a `MENUNULL` pick, asl.library, `PutDiskObject`, locale's catalogs, `ParseDate` and
  `StrConvert`, console windows (console.device units other than -1), `ZipWindow`, overlaid programs in a guest.
- **Sizes** (built 2026-12-07): kernel.bin 245,228 bytes (unchanged); `/lib/zine/guest` 124,408 -> 147,000 bytes
  (+22,592 after the review's fixes; at the first build +22,216: garea.c 5.7 KB, glayer.c 3.2 KB, bres.c 1.1 KB, bkeys.c 0.8 KB, the loader, the Workbench start and the
  probe in guest.c 3.1 KB, dos's GetVar/ExNext/Assign/CreateProc 1.8 KB, intuition's new calls 1.7 KB, the stubs
  0.8 KB, relocations; more than 14.7's 10-14 KB); `/lib/zine/libs/icon.library` 3,424 bytes and `locale.library`
  5,972 bytes, loaded only when opened; displayd 101,736 -> 101,880 (+144); zdesk 49,472 (unchanged); zine 47,368 ->
  47,868 (+500: the detach's signal handler); zine.blob -36.
- **Memory** on the stock A1200 with 4 MB fast, the desktop, a terminal and VClock open: chip 1,666 KB and fast
  2,622 KB free; VClock's guest 341 KB (its 20 KB TmpRas raster among it), `zine` waiting beside it 66 KB. With the
  Workbench VClock, Lister and Calci open as well: chip 1,632 KB and fast 1,915 KB free (the guests 341, 309 and
  244 KB).
- **Found by the tests**: a downscaled screenshot's seven-segment 7 read as a 1 looked like a wrong clock; at full size
  the clock was right (the knowledge base note says so). Editing the test script while it runs breaks bash (it reads
  the script as it goes): the run before the last one ended with a syntax error for that reason.

### 14.11 The review of the code (2026-12-07), and what was done

One independent review of the diff (a model of the sonnet class, given the diff and the code). It checked every new
LVO and stub register list against the NDK's `.fd` files and the struct offsets against its includes (all right), the
take-over build (unchanged) and displayd's two new requests (only the caller's own guest windows). Its findings:

| Finding | Done |
|---|---|
| 1: zine's SIGUSR1 handler set after the spawn (a quick detach could kill zine) | set before the spawn; the program's status on a detach is not passed on (zine ends 0: said in 14.10) |
| 2: an empty vector in our own library jumped into the stop's template (the wrong slot named; with the probe, a crash) | the slot gets `jsr gx_missing` itself |
| 3: `AssignLock` unlocked the caller's lock when the assign could not be made | the lock stays the caller's then |
| 4: `WritePixel` always answered 0 | -1 unless a rectangle of the clip held the pixel |
| 5: the desktop's characters of a key: the oldest of the last 16 | the newest first |
| 6-8: icon.library: a drawer icon without DrawerData2 refused; an aligned position past the buffer; the file's pointers kept | DrawerData2 read only when there; the check before the subtraction; NextGadget, GadgetText, SpecialInfo and the NewWindow's pointers cleared |
| 9: a region half changed when memory ran out | the new rectangles are made first, the region changed only whole |
| 10: `%q`/`%Q` swapped | `%q` the 24-hour hour, `%Q` the 12-hour one (the NDK's locale autodoc); the built-in formats in 24 hours with `%H`; ggfx checks it |
| 11: the fill walked a huge polygon's every line; products could overflow; more than 64 crossings dropped silently | the lines clamped to the clip, the edges to +-16383 (32-bit products), the 64-crossing limit said once |
| 12: a source plane of -1 (all ones) read as all zeros | read as ones |
| 13, 16: ScrollRaster across a clip region's gaps; relative `MoveWindow` from a place the desktop has not confirmed yet | left (small; said here) |
| 14, 15: a library that `gx_lib_add` cannot take stays loaded; a detached guest keeps its main Process until it ends | left (bounded) |
| 17-20: tests: Calci's check could pass with nothing drawn; a missing cache passes; Lister's status unchecked; ClipBlit's byte copy, icon images, `%q` untested | Calci compared with its window before typing; a missing cache prints SKIP lines (as other tests' missing tools do); Lister's status checked; a ClipBlit at the same bit offset and `%q`/`%Q` in ggfx (VClock's icon covers the images) |
| 21-28: nits | `GetScreenData` with `PUBLICSCREEN`; an empty `.info` refused as not an icon; `BumpRevision` reads no further than a short name; `ExNext` walks on from where it was; the rest left |

### 14.12 Tests (2026-12-07, FS-UAE, `tools/check.sh` fast mode)

`tools/zine-guest-test.sh` all five parts passed: a, b, f as before; c (stock speed: VClock from the shell and from
the Workbench, Lister, Calci, ggfx's 17 checks; the true-size pictures) and m (the 68040 with protection: VClock and
ggfx added) through `tools/check.sh` and a rerun of part c after the review's fixes. The regression list passed:
zine-test, zine-emu-test, zine-input-test, mmu-test, dpy-test, dpy-mmu-test, zdesk-test, mouse-test,
screenprefs-test, card-test (its 68030 part timed out once at its end and passed when run again), mounttest,
zup-host-test, zpkg-test.

*14.1-14.8 written 2026-12-07 from main `82a1cc0` (the code read there), the RKRM and its autodocs, the NDK 3.2's
names and numbers and the locale autodoc; the three programs' own readmes and sources (VClock's and Calci's, public
domain) for what they call; nothing of AmigaOS's code.*

## 15. Step (d) (2026-12-07): installing, the Amiga menu, ASL requesters

The plan for step (d) of section 9, built on branch `d57-stepd` from main `87a1120` (steps 0, (a), (b) and (c)
merged). Where it differs from sections 3-9 it wins; sections 12-14 stay as built. *Proposed* until 15.15 says what
was built. The order is driven by what the programs call: Lister started from the Workbench without a file was run
with `ZINE_GPROBE` first and calls asl.library's `AllocAslRequest` (-48), `AslRequest` (-60) and `FreeAslRequest`
(-54), then closes it; nothing else is missing for the three programs of step (c).

### 15.1 What the partner sees

`zine install Lister.lha` in a terminal (or "Install" on the archive in the file view) puts Lister into the user's
prefix (`~/.zine/default/Work/Lister`) and says what went where; zdesk's Zenix menu gets an **Amiga** item whose
sub-menu lists the installed programs (Lister, VClock, Calci). Picking Lister there starts it as from the Workbench;
with no file named it opens an **ASL file requester** (a GadTools window drawn by the guest: the drawer, the files
and folders of a Zenix folder, Parent, Volumes, OK, Cancel); a double click on a file (or OK) gives it to Lister, which
shows it. `zine uninstall Lister` removes what the install put there, and the menu entry with it.

### 15.2 Interface changes (claimed first, docs/claims.md and docs/frozen-interfaces.md)

No kernel change and no new system call: kernel.bin stays as it is.

- **`zine install ARCHIVE [NAME]`, `zine uninstall NAME`, `zine list`** (commands of zine's manual page, nothing
  numbered): zine gives up its set-user-id first (as for `-g`) and runs the prefix tool `/lib/zine/prefix` (15.3).
  The prefix is `$ZINE_PREFIX` or `~/.zine/default`, as for `-g` (one rule, 12.4).
- **The prefix's layout grows** (12.4's list, a file format): `SYS/Locale/Catalogs`, `SYS/Fonts`, `SYS/C` used by the
  install; the built-in assign `LOCALE:` (the prefix's `SYS/Locale`); `FONTS:` becomes two folders, the prefix's
  `SYS/Fonts` then Zenix's `/usr/share/fonts/amiga` (D38's fonts usable by guests at once); `ENV:` two folders, the
  prefix's `ENV` then `SYS/Envarc` (review 12). **`Installed/NAME`** in the prefix (outside the program's folder, which
  comes from the archive: review 2):
  what an install put where, one line each, `KIND PATH` with KIND `f` (a file the install wrote), `d` (a folder it
  made), `l` (a library it put into `SYS:Libs`), `m` (its line in the Amiga menu file), PATH absolute; `#` comments.
  `zine uninstall` reads only that list (and never removes a path outside the prefix and the menu file).
- **zdesk's Amiga menu, `~/.config/zdesk/amiga`**: the `menu` file's format (`LABEL = COMMAND`, D38), written by the
  prefix tool, shown as the Zenix menu's item "Amiga" with one sub-item per line (at most 31, the sub-menus' limit;
  more are said once). zdesk reads the file again when the Zenix menu opens and the file's time changed (one `stat`
  a menu opening), so an install shows without restarting the desktop. No `/etc/zdesk/amiga` (a system-wide one
  could come later: the rule of `conf_file` already allows it).
- **`DPY_WM_MENUPICK`'s menu 255** (D2): item `0xFFFF` `MENUPICK_NULL` ("the active window's menus closed without a
  pick") and `0xFFFE` `MENUPICK_VERIFY` ("its menus are about to show"), sent by zdesk to the focused window; displayd
  passes them on as `EV_MENU` (code 255, arg as given) **only to `WK_GUEST` windows** and answers 0 doing nothing for
  any other window, so no older program ever sees them.
- **zine and the guest** (internal: they ship in one package): `--zine FD` (was `--zine PID`): a pipe's write end;
  the guest writes the main task's return code (one byte) there when the main task ends while another task lives
  (a detach), and zine exits with that byte at once (14.10's "zine ends 0" ends). zine's SIGUSR1 handler goes.
- **`/lib/zine/libs/`** grows by `asl.library`, `diskfont.library` and `zcon.library` (the console windows' private
  library, 15.8); internal, not frozen.

### 15.3 The prefix tool, `/lib/zine/prefix` (ZEXE, run by zine as the user)

A small program of its own (not inside zine: zine is set-user-id root and every take-over start would carry it),
`user/zine/prefix.c`, about 6-8 KB:
- **The prefix made** as the guest makes it (the folder list and the `assigns` file of 12.4 in one shared helper,
  `user/zine/zprefix.c`, built into both: one rule, no copy).
- **Install**: the archive unpacked into a fresh folder under the user's `T:` (`/tmp/zine-UID/inst.PID`) by Zenix's
  own `unlha` (D33, spawned: `unlha x -q -d DIR ARCHIVE`; LZX through the same program; nothing is run from the
  archive); then the layout recognised (5.3's rules, as Aminet archives are laid out):
  - a top-level folder (with or without its drawer icon `NAME.info` beside it) is the program's folder; files at the
    top with no folder (Lister) make a folder named after the archive (`Lister.lha` -> `Lister`, or NAME);
  - the program's folder goes to `Work:NAME` whole (icons too); a folder of that name already there is refused
    unless the prefix's `Installed/NAME` names it (an earlier install: then the old install is undone first: an update);
  - inside the program's folder (or at the archive's top): `Libs/*.library` to `SYS:Libs` **only if newer** (the
    version from the library's RomTag or `$VER:` string, as Installer compares them; equal or older: kept, said),
    `Fonts/` to `SYS:Fonts`, `Catalogs/LANG/` and `Locale/Catalogs/LANG/` to `SYS:Locale/Catalogs/LANG`,
    `C/` to `SYS:C`, `Prefs/Env-Archive/` to `ENVARC:` (each file listed in `Installed/NAME`; an existing file there
    that the install did not write is kept and said); since 2026-12-27 also `S/` to `SYS:S`, a `*.library` lying
    beside the program to `SYS:Libs`, and the files `loose()` knows by name (`HippoPlayer.group` to `SYS:S`, the only
    place HippoPlayer looks);
  - **the menu entries**: each AmigaOS program (a file starting with `HUNK_HEADER` 0x3F3) at the top of the program's
    folder with a tool icon (`NAME.info`, `do_Type` `WBTOOL` 3, its name matched without case) becomes
    `LABEL = zine -w PATH` (LABEL the program's name); when the folder has no tool icon at all, each program at its
    top becomes `LABEL = zine -g PATH`; with no program at the top at all, the ones with tool icons one folder down
    (HippoPlayer's first archive: the program's folder and a support folder). The lines go to `~/.config/zdesk/amiga` (made with the folder if missing),
    replacing lines with the same command;
  - an Installer script (`Install*` with no hunk header, a text) is not run: the tool says "has an Installer script:
    not run (step 5.3 item 4); its files were copied as above".
  The output: one line per kind of thing done ("Lister: installed in Work:Lister (two Amiga tools, one library newer than
  the prefix's, one menu entry)"), errors as `zine: install: OBJECT: REASON` with the system's reasons; exit 0, 1, 2.
- **Uninstall NAME**: the list read, every `f` and `l` path removed (an `l` library only when no other program's
  `Installed/NAME` names it), `d` folders removed when empty, `m` lines taken out of the menu file, then
  `Work:NAME` itself. **List**: the installed programs and their menu commands.
- Limits said, never silent: at most 512 files an install (Aminet tools are small); a path longer than 255 bytes is
  refused; the archive's names go through unlha's own checks (no `..`, no absolute names: D33).

### 15.4 asl.library, loaded on demand (`user/zine/libs/asl.c`)

A real disk library like 14.4's, written against the public autodoc (asl.doc) and the NDK's structures, **built from
our own GadTools and Intuition through their bases** (it opens intuition, graphics, gadtools and dos as a native
library would): every window it opens is an ordinary guest window, and it is a strong test of step (b)'s GadTools.
- **Calls**: `AllocAslRequest` (with tags), `AslRequest` (with tags), `FreeAslRequest`, the old `AllocFileRequest`,
  `RequestFile`, `FreeFileRequest`; `AbortAslRequest`/`ActivateAslRequest` accepted (no other task can reach a modal
  requester here: nothing to do). The structures the NDK's `libraries/asl.h` gives: `FileRequester` (`fr_File` 4,
  `fr_Drawer` 8, `fr_LeftEdge`.. 22, `fr_NumArgs` 32, `fr_ArgList` 36, `fr_UserData` 40, `fr_Pattern` 52),
  `FontRequester` (`fo_Attr` 8, pens, `fo_UserData` 20, `fo_TAttr` 32), `ScreenModeRequester` (`sm_DisplayID` 0 ...
  `sm_UserData` 46); each allocated with the library's private state after it.
- **The file requester**: a window on the public screen (or `ASLFR_Window`'s screen; `ASLFR_SleepWindow` drops the
  parent's input as `EasyRequest` does) with the title (`ASLFR_TitleText`), a `LISTVIEW_KIND` of the drawer's entries
  (folders first, marked "(dir)"... drawn as ASL draws them: names left, "Drawer" right), `STRING_KIND` gadgets for
  the drawer and the file (and the pattern with `ASLFR_DoPatterns`), buttons OK (`ASLFR_PositiveText`), Volumes,
  Parent, Cancel (`ASLFR_NegativeText`). Tags honoured: `InitialDrawer`, `InitialFile`, `InitialPattern`,
  `InitialLeftEdge/TopEdge/Width/Height`, `DoSaveMode` (a file that does not exist may be typed), `DrawersOnly`,
  `RejectIcons`, `AcceptPattern`/`RejectPattern` (dos `MatchPatternNoCase`), `DoMultiSelect` (one file still gives
  `fr_NumArgs` 1 and an `fr_ArgList`), `Flags1/Flags2` for the same bits, `UserData`. Not done (said in the notes):
  `FilterFunc`/`HookFunc`/`IntuiMsgFunc` hooks are called with the NDK's arguments only for the filter; sorting
  options other than by name.
- **Volumes**: the guest's assigns and Amiga volume names as one list (dos `LockDosList`/`NextDosEntry`/`UnLockDosList`
  /`FindDosEntry` built in gdos.c over the assign table: `DLT_DIRECTORY` entries with their BSTR names, and the same
  for `Zenix:` and `Home:`; programs that list volumes get them too).
- **Answers**: OK, Return in the file gadget or a double click on a file -> TRUE, `fr_Drawer` the drawer as typed or
  walked ("Home:", "Zenix:usr/share", or the program's own relative form), `fr_File` the name; Cancel, Esc or the close
  gadget -> FALSE with `IoErr` 0. The strings live in the request's state until the next `AslRequest` or
  `FreeAslRequest` (the autodoc's rule).
- **The font requester**: the font names from `AvailFonts` (diskfont.library, 15.5; built-in topaz always), a list of
  the chosen font's sizes (by number; the size nearest to the one before is kept when another font is clicked), the
  rows chosen shown, OK and Cancel; a sample line drawn in the chosen font; `fo_Attr`/`fo_TAttr` filled
  (`InitialName/Size/Style/Flags`, `FixedWidthOnly`, `MinHeight`/`MaxHeight` honoured; the pens and style gadgets of
  `DoFrontPen`/`DoStyle` are not drawn yet, said).
- **The screen mode requester**: one list of the modes the desktop can show its guests on (the public screen's: its
  width, height and depth; guests have no screens of their own before step (f)); OK fills `sm_DisplayID` (the
  NDK's `HIRES_KEY`/`HIRESLACE_KEY`/`SUPER_KEY` of the desktop's mode), the sizes and depth; Cancel FALSE.
- Size about 8-10 KB, paid only when a program opens asl.library.

### 15.5 diskfont.library and fonts other than topaz 8 (`user/zine/libs/diskfont.c`)

- **Take-over's font code shared** (14.10's "behind a file-access hook"): bfont.c's `OpenDiskFont` and `AvailFonts`
  read their files through four helpers (the file's bytes, the next `.font` in `FONTS:`, `LoadSeg`, adding a font to
  graphics' list); the take-over build keeps its in-memory-volume helpers (its object compared before and after: the
  blob within a few bytes), the guest's library gets dos-based ones (`Open`/`Read` into `AllocVec`, `Lock`/`ExNext`
  over each folder of `FONTS:`, dos `LoadSeg`, graphics `AddFont`). display/server/amifont.c (plain C) checks every
  `.font` and font file before it is loaded, as in take-over mode.
- **graphics**: `AddFont`, `RemFont`; `OpenFont` finds a loaded font by name and size (it does already); `SetFont`
  of a disk font draws through bdraw.c, which already handles proportional fonts, kerning and other heights
  (take-over's code, 16.13 of d29).
- **Intuition**: a window's `IFont` stays the screen's topaz 8; `OpenWindowTags`' `WA_` and GadTools' `ng_TextAttr`
  open their font with `OpenFont` and, if not loaded, are drawn in topaz (as AmigaOS does without diskfont).
- Size about 4-6 KB with amifont.c, paid only when opened.

### 15.6 icon.library's `PutDiskObject` (and `DeleteDiskObject`, `PutDefDiskObject`)

Write the format `GetDiskObject` reads (14.4, the layout checked on real icons): the DiskObject with its Gadget, the
DrawerData for a drawer, the render and select Images with their planes, the default tool, the tool types, the tool
window; a written icon read back gives the same structure (gasl checks it). `DeleteDiskObject` deletes `NAME.info`;
`PutDefDiskObject` writes `ENVARC:Sys/def_TYPE.info`. About 1 KB in icon.library.

### 15.7 locale: catalogs, `ParseDate`, `StrConvert`

- **Catalogs**: `OpenCatalogA` reads `LOCALE:Catalogs/LANGUAGE/NAME` (then `PROGDIR:Catalogs/LANGUAGE/NAME`), an IFF
  `FORM CTLG` (`FVER`, `LANG`, `CSET`, `STRS`: ID, length, the string padded to a long; the NDK's catalog format as
  CatComp writes it, the locale autodoc): each chunk's length checked against the file. LANGUAGE is `OC_Language`, else
  the locale's preferred languages: the prefix's `ENV:Language` (a line, "svenska"), else `$LANG`'s language mapped to
  AmigaOS's names (sv svenska, de deutsch, fr français, it italiano, es español, nl nederlands, da dansk, no norsk,
  fi suomi, pl polski; others none), else none (English built in, as now). `GetCatalogStr` finds the ID (binary
  search: the IDs are sorted when read); `CloseCatalog` frees it.
- **`ParseDate`** (the English formats of the built-in locale's `%`-codes, through its hook), **`StrConvert`**
  (`SC_ASCII`: the string as it is; `SC_COLLATE1`/`2`: the upper-case form the built-in English collation compares),
  **`StrnCmp`** with the same types.

### 15.8 Console windows: `CON:` and `RAW:` on the desktop (`user/zine/libs/zcon.library`, private)

(Replaced by 18.4 and section 19: the window is a terminal over a pty, not a console the guest draws.)

`Open("CON:x/y/w/h/TITLE/OPTIONS")` (and `RAW:`; also the startup code's own CLI window of a Workbench-started CLI
program) opens a guest window holding a small console: text written with `Write` drawn in topaz 8, `\n`, `\r`, `\b`,
`\t`, `\f`, the bell (`DisplayBeep`), the window scrolled with `ScrollRaster`, the CSI sequences programs commonly send
(`ESC[nA..D` cursor moves, `ESC[H`, `ESC[J`, `ESC[K`, `ESC[0..7m` with pens, `ESC[0 p` cursor off/on, others skipped);
`Read` gives a typed line (CON:: the line edited with Backspace, Return ends it) or the keys as they come (RAW:);
options `CLOSE` (the close gadget gives end of file), `WAIT` (stays open after the last `Close` until the close
gadget), `AUTO` (opened at the first write), `INACTIVE`, `NOSIZE`, `SMART`/`SIMPLE` (accepted). The runtime's gdos.c
loads the private library on the first `CON:`/`RAW:` and calls its four vectors (open, read, write, close) with the
FileHandle; nothing of it is in the runtime. About 3-4 KB.

### 15.9 Intuition: `ZipWindow`, `MENUVERIFY`, `MENUNULL`

- **`ZipWindow`**: switches between the window's two boxes, the normal one and `WA_Zoom`'s (or, without one, the
  smallest size `WindowLimits` allows at the same place), through `WS_PLACE` (14.2); a zoom gadget in the title bar
  when `WA_Zoom` is given (Intuition's place: left of the depth gadget), giving `IDCMP_CHANGEWINDOW`.
- **`MENUNULL`**: a menu of this window closed without a pick gives `IDCMP_MENUPICK` with `Code` `MENUNULL` (0xFFFF)
  (`MENUPICK_NULL`, 15.2). zdesk sends it when the active program's menus close by Esc, a click outside or a release
  over nothing.
- **`MENUVERIFY`**: a window with `IDCMP_MENUVERIFY` gets the message (`Code` `MENUHOT`) when zdesk is about to show
  its menus (`MENUPICK_VERIFY`); **the menus do not wait** for the reply and a `MENUCANCEL` reply does not stop them
  (zdesk would have to wait on a guest: a hung program would hang the bar). The reason MENUVERIFY exists on AmigaOS
  (Intuition locks the screen's layers while menus show, so a program finishes its drawing first) does not apply:
  nothing is locked here. Programs that want the right button for themselves use `WFLG_RMBTRAP`, which works (13.2).
  Said in the notes.

### 15.10 Overlaid programs in a guest

The guest's loader accepts an overlaid program as take-over mode does (d29 16.6): the root loaded with hunk.c, the
overlay table and the hunk table kept, the file kept open as the overlay handle (`pr_SegList`'s and the table's
fields as the Guru Book describes); the overlay supervisor's node loads (dos `LoadSeg` with a 0 name, its table and
handle, as take-over answers them) go through hunk.c's `zh_node` / `zh_load_node`, the same calls take-over uses (shared code; only the file access is the
guest's). Nested overlays are refused as there. About 1 KB in the runtime. Tested with take-over's own `zovl` test
program run as a guest.

### 15.11 reqtools.library, a native library (only if its readme allows a test to fetch it)

`util/libs/ReqToolsUsr.lha` is read first: if its licence lets a test fetch it (freely distributable, no permission
needed), the test fetches it with aminet-fetch.sh into the prefix's `SYS:Libs` and our `greq` (C, the NDK's names)
calls `rtEZRequestA` and `rtFileRequestA`; whatever it stops at is fixed when small, otherwise listed for step (e)
(reqtools uses its own gadgets and BOOPSI images, close to MUI's needs). If the readme does not allow it, it is not
fetched and this is said.

### 15.12 Memory, size, protection and tests

- **Sizes** (*proposed*): kernel.bin unchanged; zine within a few hundred bytes (`install`/`uninstall`/`list`, the
  pipe instead of the signal); the take-over blob within a few bytes (bfont.c's hooks); `/lib/zine/guest` +2-4 KB
  (the dos list, overlays, `ZipWindow`/`MENUNULL`, the console's loader, the pipe); `/lib/zine/prefix` 6-8 KB, run
  only by `zine install`/`uninstall`/`list`; asl 8-10 KB, diskfont 4-6 KB, zcon 3-4 KB, each loaded only when opened;
  displayd +50 bytes (the menu 255 filter); zdesk +0.5-1 KB (the Amiga sub-menu, the file's time). Measured and
  reported in 15.15 with free memory on the stock A1200 + 4 MB fast with Lister and its requester open.
- **Protection**: nothing new; part `m` runs gasl with protection on; mmu-test and dpy-mmu-test unchanged.
- **`gasl`** (ours, C like ggfx): opens asl.library; the file requester on a test folder (the test clicks a file and
  OK, it prints `gasl: file DRAWER NAME`); Cancel (`gasl: cancel`); the font requester (picks a test font from
  `/tests/fonts` through `FONTS:`), then opens it with `OpenDiskFont` and draws a line of text in it in its window
  (pixels: taller glyphs than topaz's); the screen mode requester's OK (`sm_DisplayID`, the desktop's size);
  `PutDiskObject` then `GetDiskObject` of the written icon (tool types equal); a catalog (the test writes a small
  `CTLG` file into the prefix's `LOCALE:Catalogs/svenska`) read through `ENV:Language`; `ParseDate`/`StrConvert`;
  `LockDosList` lists `Work` and `Home`; a `CON:` window written to and read from (keys typed); `ZipWindow`
  (`CHANGEWINDOW` with the zoom box); `MENUNULL` after Esc on its open menu; the detach status (a second program
  that detaches and returns 5: zine's status 5).
- **`tools/zine-guest-test.sh` part `d`** (the stock A1200 + 4 MB fast, registered in check.sh's SPLIT, in STOCK for
  the screenshots if needed): `zine install` of the three step (c) archives (fetched as in part c) into a fresh prefix,
  its output and the prefix's files checked (`Work:vClock/vClock`, Lister's folder named from the archive, the menu
  file's three lines); zdesk started after one install and the menu file changed under it (a fourth line after a second
  install shows without a restart); the Zenix menu opened from the keyboard, the Amiga sub-menu (a screenshot, its
  pixels), Lister picked: its ASL file requester (a screenshot, pixels), a file of `/tests` picked by a double click,
  Lister showing it (its window's title or pixels); `zine uninstall Calci` (its files and menu line gone, the others
  kept); gasl's lines; true-size screenshots (the requester, the Amiga menu, gasl's window in the disk font) into the
  partner's folder. Part `m`: gasl and an install with protection on.
- **The regression list** of step (c) plus `zine-test` (bfont.c's hooks), `font-test` if bfont/amifont change.

### 15.13 Order of work and the cut line

1. The prefix tool, `zine install`/`uninstall`/`list`, zdesk's Amiga menu (6-8 h).
2. asl.library's file requester, the dos list, Lister's requester from the menu; part d's install, menu and requester
   checks (8-10 h). **This is the minimum** the task names; the branch is merge-ready at this point.
3. diskfont.library (bfont.c's hooks), the font requester, gasl's font line (4-5 h).
4. The detach status, `ZipWindow`, `MENUNULL`/`MENUVERIFY`, `PutDiskObject`, `ParseDate`/`StrConvert`, the screen
   mode requester (4-5 h).
5. Catalogs, console windows (4-6 h); overlays, reqtools (3-5 h).
In all about 30-40 hours. If the work grows past about 35 hours it stops at a clean, merge-ready point after item 2 at
least, and what is not done is listed in 15.15 for a later step.

*15.1-15.13 written 2026-12-07 from main `87a1120` (the code read there), the asl, diskfont, icon, locale, dos and
intuition autodocs, the NDK 3.2's names and numbers, and Lister's probe run; nothing of AmigaOS's code.*

### 15.14 The review (2026-12-07), and what was done with each finding

One independent review of 15.1-15.13 (a model of the sonnet class, given the note and the code; it checked the asl
LVOs against asl_lib.fd and the request structures against the NDK's asl.h). Taken into the text above where marked;
the rest decided here (these lines win over 15.1-15.13 where they differ):

| Finding | Done |
|---|---|
| 1: a menu line from archive names runs through `sh -c` | the PATH in the command is single-quoted (`'` written as `'\''`); a LABEL keeps only printable characters without `=`, cut to 40; a name with a control byte or a newline is refused, said |
| 2: an archive could bring its own list and make uninstall delete anything | the list is the prefix's `Installed/NAME`, never in the program's folder; uninstall removes only paths under the prefix's `Work/NAME`, `SYS/Libs`, `SYS/Fonts`, `SYS/Locale`, `SYS/C`, `SYS/Envarc` (no `..` part, `lstat`: a link is removed as a link, never followed) and only lines of the Amiga menu file equal to the ones the list names |
| 3: NAME unchecked | letters, digits, `. _ - +` and space, not starting with `.`, at most 30 bytes; matched exactly |
| 4: LZX needs `unlzx`; the size limit | the archive's first bytes choose `unlha` or `unlzx`; `-L 16` (16 MB unpacked at most), at most 512 entries counted after the unpack (the unpack's folder removed when over) |
| 5: unpacking into `/tmp` costs RAM twice | unpacked into the prefix's own `Work/.inst-PID`, then renamed into place; removed on every way out |
| 6: no transaction, two installs at once | `Installed/NAME` is written before each copy (an interrupted install is undone by `uninstall`); the menu file is written whole to a new file and renamed; a lock file `.lock` in the prefix (`O_EXCL`), refused with a line saying so while it exists |
| 7: "only if newer" needs a hunk parser | not done: a library already in `SYS:Libs` is kept and said, an absent one copied; the runtime's own libraries (`/lib/zine/libs`) are found first anyway (said) |
| 8: the set-user-id | dropped first, `ZINE_PREFIX` and `HOME` read after it |
| 9: `sm_UserData` is at 44 | 44 (the code; gasl checks the offsets) |
| 10: zdesk's Zenix menu has no sub-menu path | built: a second item list (`amiga`, 31 at most, more said once on zdesk's error output), the "Amiga" item's sub-items made from it, the pick runs the sub-item's command; its size measured |
| 11: the pipe against `sys_wait` | the guest writes the byte into the pipe and then sends SIGUSR1; zine's handler reads it (it is there before the signal) and exits with it; a fault still ends in `sys_wait`'s 139 |
| 12: ENV:, ENVARC:, LOCALE: | `ENV:` two folders (ENV then Envarc); `SYS/Locale/Catalogs` and `LOCALE:` in the shared prefix helper |
| 13: "Install" in the file view | not in this step (15.1's mention dropped; listed for later) |
| 14: zine needs unlha; packages, pages | the zine package depends on archive; the libraries and the prefix tool in its file list and mkroot.sh; zine's and zdesk's manual pages |
| 15: CON: as a second terminal emulator | **changed**: no console in the runtime or a library. A `CON:` window is a `term` window: the guest opens a pty of its own and starts `term -e /bin/sh -c 'stty ...; cat PTY & exec cat > PTY'`, so the line editing is the pty's and the drawing term's (the one system); Amiga's 0x9B CSI is written as `ESC [`. `term` gains a window title option. If this is not reached it is listed for later |
| 16: scope | the task names every item; the order of 15.13 stays, each item tested on its own lines in gasl so any cut point is testable |
| 17: menu 255 only for app menus | zdesk sends it only for the active program's menus, never the Zenix menu's; 255 with item 0xFFFE/0xFFFF reserved (an item 255 with sub-item 254/255 cannot be meant) |
| 18: MENUVERIFY changes come too late | said in the notes: a program that changes its menus in its MENUVERIFY answer shows them changed at the next opening |
| 19: other archive layouts | exactly one top-level folder (its `.info` and loose `*.readme`/`*.doc`/`*.info` beside it allowed): the program's folder; anything else: everything at the top into a folder named from the archive; `Libs/`, `Fonts/`, `C/` stay in the program's folder as well as being copied (small) |
| 20: icons read for the menu; too many entries | only the first 78 bytes, the magic and version checked; without tool icons at most eight Amiga tools become entries (said) |
| 21: errors of a program started from the menu are not seen | listed for later (a requester or the desktop's log) |
| 22: asl's limits, names, locks | 1000 entries, "(more not shown)" as the list's last line; names are Latin-1 from dos already; the multi-select WBArg's lock unlocked at the next request and at free; a parent window that closes meanwhile: the requester is modal in the same task, so it cannot |
| 23: a host test of the prefix tool | not in this step: the hostile cases (a name with `;`/`$()`, a forged list, `..` in uninstall, two top-level folders, a second install) are run in part d on the Amiga instead, with archives packed at test time |
| 24: negative checks, the blob after bfont.c | uninstall of `../x` and of an unknown name refused; install over a folder not installed refused; zine-test after the bfont.c change |
| 25: order | `LockDosList` before the asl window; zdesk's menu after install/uninstall/list work; reqtools' readme read first, outside the estimate |

### 15.15 As built (2026-12-07, branch d57-stepd, FS-UAE)

Built as 15.2-15.12 and 15.14's answers say, with these details read from the code:
- **Files**: `user/zine/prefix.c` (`/lib/zine/prefix`), `user/zine/zprefix.[ch]` (the prefix's place and folders, built
  into the runtime and the tool), `user/zine/libs/asl.c`/`.S`, `diskfont.c`/`.S`/`dfhook.h` (take-over's `bfont.c`
  with `-DZFONT_LIB`: its file access through four hooks; the blob's object -12 bytes, its behaviour the same),
  `icon.c` (PutDiskObject in two passes: counted, then written), `locale.c` (catalogs, ParseDate, StrConvert), dos's
  list and the overlay loader in `gdos.c`/`guest.c`, `ZipWindow`, `AddFont`/`RemFont`, OpenFont from graphics' font
  list in `gintui.c`, `MENUNULL`/`MENUVERIFY` in `gmenu.c`; zdesk's Amiga sub-menu (`conf.c`, `bar.c`); the menu 255
  filter in displayd; `tools/tests/zine/gasl.c`, `tools/zine-arcs.py` (hostile and LZX archives packed with
  tools/mkarc.py's writer at test time).
- **The detached program's status** (15.2 said a pipe): Zenix's spawn passes only descriptors 0-2 to a child, so the
  guest writes the byte into a new file in its checked T: folder (`detach.ZINEPID`, `O_EXCL` after an unlink) before
  the signal, and zine reads it only when `lstat` shows the user's own plain file.
- **Moving the program's folder into `Work:`**: Zenix's file server refuses to rename a folder into another parent
  (EXDEV); the tool renames when it can, else copies and removes.
- **The install lock** is `/tmp/zine-UID/install.lock` (a RAM disk: no stale lock after a crash or reboot), not in the
  prefix; an existing file kept by an install is listed as `k` (another program's uninstall then leaves it).
- **zdesk** gives the guest's environment to the programs it starts; the tests start it with `ZINE_GDEBUG`, and the
  guest says "window N shown" at a window's first picture (the tests wait on it instead of a time).
- **asl's file requester** grows its list to the height a program asks (`ASLFR_InitialHeight`: Lister's 234 lines
  give 15 rows); Cancel puts `fr_File`/`fr_Drawer` back as they were; no `REFRESHWINDOW` (smart refresh).
- **Overlaid programs** run as guests (take-over's `zovl` test program: both nodes loaded by `LoadSeg(NULL, table,
  handle)` through hunk.c's `zh_node`/`zh_load_node`).
- **Left for later** (not reached in this step, decided in 15.14): console windows (`CON:`/`RAW:` through a pty and
  `term`: Zenix has no `stty` and a spawn passes only descriptors 0-2, so the bridge needs its own small program),
  reqtools.library (its readme not read, nothing fetched), "Install" in the file view, a zoom gadget drawn in the
  title bar (`ZipWindow` works from the program), `GetDefDiskObject` reading `ENVARC:Sys/def_*`, the font
  requester's pen and style gadgets, asl's hooks and sorting options, errors of a program started from the menu shown
  to the user (they go to zdesk's output), stale `Work/.inst-PID` folders after a crash removed at the next install.

### 15.16 The review of the code (2026-12-07), and what was done

One independent review of the diff (a model of the sonnet class, given the diff and the code). It checked the LVOs
and register lists of asl, icon, diskfont, locale and the new stubs against the NDK's `.fd` files and the request,
Catalog, Image and DosList offsets against its includes (right but for finding 1), the menu quoting, `allowed()`, the
set-user-id drop, the take-over side of `bfont.c` (unchanged) and the frozen entries. Its findings:

| Finding | Done |
|---|---|
| 1: `LDF_*` were 1, 2, 4; the NDK has `LDF_READ` 1, `LDF_WRITE` 2, `LDF_DEVICES` 4, `LDF_VOLUMES` 8, `LDF_ASSIGNS` 16 (and asl and gasl used the same wrong numbers, so the test passed) | the NDK's numbers in gdos.c, asl.c and gasl.c |
| 2: an unreadable or too big menu file was taken as empty and replaced | only a missing file is empty; anything else refused, nothing written |
| 3: `tool_icon` copied a long name into 64 bytes on the stack | names that do not fit are skipped |
| 4: the detach file in `/tmp/zine-UID` could be a planted link | written only in T:'s checked folder, `O_EXCL` after an unlink; zine reads it only when `lstat` shows the user's own plain file |
| 5: `LockDosList` freed the list twice after a failed allocation and freed a list still held | the list kept while any `LockDosList` holds it; the pointer cleared after a free |
| 6: a failed copy still said "installed" | counted; the install fails and is undone |
| 7: a library kept for a second program was removed with the first | an existing file the install keeps is listed as `k`; uninstall leaves a file another list names as `l` or `k` (frozen entry grown) |
| 8: a stale lock in the prefix after a crash | the lock in the user's `/tmp` folder (a RAM disk) |
| 9: paths cut by `snprintf` (a long `ZINE_PREFIX` could make `rm_r` remove another folder) | every one checked |
| 10: a list line written before the file was made | written after a successful `O_EXCL` open |
| 11: `zine list` now hides a program named list | said in the manual page (`zine ./list`) |
| 12: `PutDefDiskObject`'s folder and names | `SYS/Envarc/Sys` made with the prefix; `WBDEVICE` as `def_disk`; that `GetDefDiskObject` does not read them back is said (15.15) |
| 13: the Gadget's `UserData` overwritten | kept, set to 1 only for a drawer with `DrawerData2` |
| 14: font sizes above 255 | a 16-bit field |
| 15: `REFRESHWINDOW` asked and never answered | not asked (every guest window is smart refresh) |
| 16: Cancel left a clicked name in `fr_File` | both fields put back on Cancel |
| 17: a language with `/` or `:` | refused (no catalog) |
| 19: `OpenFont`'s case folding of non-letters | only A-Z folded |
| 18, 20-22 | left: the fonts of both FONTS: folders listed (a name may come twice), the verify sent to the focused window (the server drops it for other kinds), `StrConvert`'s English collation (upper case, said in the notes), an update that fails after removing the old install |
| 23: tests | uninstall of evil checked; an overlaid program, the badname archive's one line; the rest (forged lists, `..` in archives, which unlha refuses and arc-test checks) left |

### 15.17 Sizes, memory and tests (2026-12-07, FS-UAE)

- **Sizes** (built 2026-12-07): kernel.bin 245,228 bytes (unchanged); `/lib/zine/guest` 147,000 -> 151,260 (+4,260:
  dos's list, overlays, `ZipWindow`, the fonts' list, the null pick, the detach status, the test mark); on demand
  asl.library 12,772, diskfont.library 10,268 (amifont.c's checks in it), icon.library 3,600 -> 5,420 (writing),
  locale.library 5,988 -> 9,308 (catalogs, `ParseDate`); `/lib/zine/prefix` 24,956 (libz's directory and file
  helpers; run only by `zine install`/`uninstall`/`list`); zine 47,868 -> 48,440 (+572); displayd 101,880 -> 101,928
  (+48); zdesk 49,472 -> 50,216 (+744); zine.blob 146,700 -> 146,688 (-12). Take-over mode and other programs load
  none of the new files.
- **Memory** on the stock A1200 with 4 MB fast, the desktop and Lister open on a file picked in its ASL requester:
  chip 1,754 KB and fast 2,620 KB free; Lister's guest 385 KB.
- **Esc in a string gadget** (found by the test): the guest's string gadget took Esc and left without a message, so
  a requester whose file gadget was active could not be cancelled from the keyboard; the Esc is now also given to the
  window as `VANILLAKEY` 27 (said in the notes: Intuition's own behaviour there is not documented in the autodocs).
- **Tests** (`tools/check.sh`, fast mode; parts c and d at stock speed): zine-guest-test all six parts, 165 checks
  (part d: the three archives installed, an LZX one, a name that would run a command quoted and nothing run, the
  refusals, uninstall, Lister picked from the Amiga menu with its ASL file requester and a file typed there shown by
  Lister, gasl's 20 checks: offsets, dos's list, a catalog, ParseDate, StrConvert, icons written, ZipWindow, the file,
  font and screen mode requesters, a disk font drawn, MENUVERIFY and MENUNULL, a detached program's status 5, take-over's
  overlaid zovl as a guest; part m: an install and gasl's checks with memory protection); zine-test (with
  `ZENIX_NDK_FD`: no part skipped), zine-emu-test, zine-input-test, mmu-test, dpy-test, dpy-mmu-test, zdesk-test,
  mouse-test, screenprefs-test, card-test, mounttest, zup-host-test, zpkg-test, docs-check all passed.

## 16. Step (e), part 1 (2026-12-07): BOOPSI and MUI programs with OpenMUI

The plan for the first half of step (e) of section 9, built on branch `d57-stepe` from main `8def84d` (steps 0 and
(a)-(d) merged). Where it differs from sections 3-9 it wins; sections 12-15 stay as built. *Proposed* until 16.13
says what was built. The order is driven by the stop line, as in step (c): OpenMUI's simplest demo (`HelloZune`, a
window with a button: OpenMUI's own tutorial example) was run first with `ZINE_GPROBE`, and it stops at
dos `GetProgramName` (-576), exec `AllocAbs` (-204) and `MakeLibrary` (-84) (its startup code and the library's own
init), then intuition `MakeClass` (-678) five times: muimaster.library makes its classes on BOOPSI's root class, and
without it nothing more happens. Everything after BOOPSI is found the same way, one stop at a time.

### 16.1 What the partner sees

`zine -g HelloZune` (OpenMUI's tutorial program) opens a MUI window on the desktop: its title, the "Hello Zune" button
drawn in MUI's look, the button pressed by a click, the window closed by its close gadget (or Esc, MUI's own key).
Then OpenMUI's other tutorial programs (`Notify`, `HGroup`, `VGroup`), and a small freely licensed MUI program from
Aminet (its licence read from its readme first). A user's own `muimaster.library` (MUI 3.8, never shipped, never
used by a test) put into the prefix's `SYS:Libs` is used instead of OpenMUI.

### 16.2 OpenMUI: built from its own repository, never committed here

- **Where it comes from**: `tools/openmui-build.sh FOLDER` clones OpenMUI (`$ZENIX_OPENMUI_REPO`, default the public
  `github.com/creep-ltx/openmui`) at a pinned commit (1.1b4 when this was written; 1.3b13, `3eb0a83`, since 2026-12-30, where the example HelloZune is
  called HelloMUI) into a cache outside the repository
  (`~/.cache/zenix-openmui`), builds its library, class files and tutorial examples there with the AmigaOS cross
  compiler (its own `GNUmakefile`; nothing in OpenMUI's repository is changed), and copies the stripped files to
  FOLDER. The test (part `e`) puts them on the test disk (`/tests/aminet/openmui`, as step (c)'s archives). Without a
  compiler or the source the part says `SKIP`.
- **Decided: a test builds it, the package comes later.** The partner decided OpenMUI ships as its own package
  (decisions.md, 2026-11-17). A Zenix package needs a build of OpenMUI that Zenix's own build cannot make (another
  compiler, another project's release): that package is part 2's (16.16). This step fixes only where it goes:
  **`/lib/zine/openmui/Libs`** (`muimaster.library` and `OpenMUI/*.mui`); the test copies the build there, as the
  package will.
- **Licence**: the AROS Public License 1.1 (OpenMUI's `LICENSE`; parts LGPL 2.1, its `LEGAL`); a 68k library run by the
  guest is a separate work, never linked with Zenix's GPL code; nothing of it is in this repository.

### 16.3 Which muimaster.library: the user's first, then OpenMUI

`LIBS:` becomes **two folders**: the prefix's `SYS/Libs`, then `/lib/zine/openmui/Libs` (the multi-folder assign of
12.4, the rule `FONTS:` already follows: the first folder that holds the name wins). So
`OpenLibrary("muimaster.library")` finds a user's own copy in the prefix first and OpenMUI's otherwise, and OpenMUI's
class files (`LIBS:OpenMUI/X.mui`) are found beside it. MUI 3.8's own classes live in `MUI:Libs/mui`; the user names
the `MUI:` assign in the prefix's `assigns` file (`MUI: /home/ann/MUI`), as AmigaOS's MUI installer adds it to
`S:User-Startup`. Documented in zine's manual page. The runtime's own libraries (`/lib/zine/libs`) stay first for the
names they have (14.4); muimaster is not one of them.

### 16.4 BOOPSI, loaded on demand (`user/zine/libs/boopsi.library`, private)

Intuition's BOOPSI is about 15 KB that most window programs (VClock, Lister, Calci, every GadTools tool) never call.
So it is **a library of its own, loaded the first time a program calls one of its functions**, and every other guest
and take-over mode pay nothing:
- **The intuition slots**: `NewObjectA` -636, `DisposeObject` -642, `SetAttrsA` -648, `GetAttr` -654,
  `SetGadgetAttrsA` -660, `NextObject` -666, `MakeClass` -678, `AddClass` -684, `RemoveClass` -708, `FreeClass` -714,
  `DoGadgetMethodA` -810, `ObtainGIRPort` -558, `ReleaseGIRPort` -564, `GadgetMouse` -570, `DrawImageState` -618,
  `PointInImage` -624, `EraseImage` -630 start as `jsr gx_boopsi` in intuition's jump table (the missing-call stop's
  trick: the return address names the slot). The first call loads `/lib/zine/libs/boopsi.library` (14.4's loader),
  copies its vectors for those slots into intuition's table, flushes the cache (`GUEST_CACHE`) and continues into the
  slot with the program's registers untouched. Later calls go straight to the library: no extra cost.
- **What it holds** (written from the intuition autodocs, `classes.h`/`classusr.h`/`imageclass.h`/`gadgetclass.h`/
  `icclass.h` names and numbers): the class list and `MakeClass`/`AddClass`/`RemoveClass`/`FreeClass` (the NDK's
  52-byte `IClass`; an object's hidden 12-byte `_Object` header in front of its handle; `cl_InstOffset` the
  superclass's offset + size; a class with objects or subclasses is not freed: `FreeClass` answers FALSE);
  `NewObjectA` (`OM_NEW` to the true class: the root class allocates `SIZEOF_INSTANCE` once), `DisposeObject`
  (`OM_DISPOSE`), `SetAttrsA` (`OM_SET`), `GetAttr` (`OM_GET`), `SetGadgetAttrsA` (`OM_SET` with a `GadgetInfo` when the
  gadget is in a window), `DoGadgetMethodA`, `NextObject` (a MinList of objects added by `OM_ADDTAIL`),
  `ObtainGIRPort`/`ReleaseGIRPort`, `GadgetMouse`, `DrawImageState`/`PointInImage`/`EraseImage` (an `Image` whose
  `Depth` is `CUSTOMIMAGEDEPTH` -1 is a BOOPSI image: `IM_DRAW`, `IM_HITTEST`, `IM_ERASE`; a plain one as `DrawImage`).
- **The public classes**, as the autodocs describe them: `rootclass` (OM_NEW/DISPOSE/ADDTAIL/REMOVE/SET/GET/NOTIFY/
  UPDATE/ADDMEMBER/REMMEMBER as the root class answers them), `icclass` (`ICA_TARGET`, `ICA_MAP`, `ICTARGET_IDCMP`:
  an `IDCMP_IDCMPUPDATE` message whose `IAddress` is a copy of the tag list, freed when replied), `modelclass` (a
  broadcast to its members), `imageclass` (`IA_*`, `IM_DRAW`/`IM_DRAWFRAME`/`IM_HITTEST`/`IM_ERASE`/`IM_HITFRAME`/
  `IM_ERASEFRAME`), `frameiclass` (`FRAME_DEFAULT`, `FRAME_BUTTON`, `FRAME_RIDGE`, `FRAME_ICONDROPBOX`, recessed,
  `IM_FRAMEBOX`), `sysiclass` (`SYSIA_Which`: the depth, zoom, size, close, arrow, check mark and MX images drawn from
  the DrawInfo's pens at Intuition's sizes; `SYSIA_Size`), `fillrectclass`, `itexticlass`, `gadgetclass` (`GA_*`,
  `GM_HITTEST`, `GM_RENDER`, `GM_GOACTIVE`, `GM_HANDLEINPUT`, `GM_GOINACTIVE`, `GM_LAYOUT`), `buttongclass`,
  `frbuttonclass`, `propgclass` (`PGA_*`, the knob dragged and the container paged, `PGA_Top` notified while it
  moves), `groupgclass`, `strgclass` (`STRINGA_*`, a string gadget's editing). Where Intuition's own prop and string
  gadgets already compute the same thing (the knob's box from a `PropInfo`, a key's effect on a `StringInfo`), the
  pure part is moved out of ggad.c into a shared file built into both (*as built: `bprop.h`, the knob's arithmetic as
  inline functions in ggad.c and boopsi.library*; one rule, as bfont.c is shared with diskfont.library).
- **The runtime's part (Intuition's input)**: a gadget of type `GTYP_CUSTOMGADGET` in a window's list is answered
  through its class: `GM_HITTEST` on a press inside its box, then `GM_GOACTIVE`, `GM_HANDLEINPUT` with each mouse event
  (an `InputEvent` with the qualifiers and the mouse in the gadget's coordinates) until it answers `GMR_NOREUSE`/
  `GMR_REUSE` (with `GMR_VERIFY`: `IDCMP_GADGETUP` with the code it gave), then `GM_GOINACTIVE`; `GM_RENDER`
  (`GREDRAW_REDRAW`) from `AddGList`/`RefreshGList`/the window's first drawing and its frame redraw; `GM_LAYOUT` for
  `GFLG_RELSPECIAL` gadgets at the open and at a resize; a `GadgetInfo` (screen, window, its RastPort and layer, the
  domain, the pens, the DrawInfo) built by the runtime. A method is sent by calling the class's hook (`h_Entry` with
  a0 the class, a2 the object, a1 the message): a few instructions of assembler. About 1.5 KB in the runtime, the
  only BOOPSI code every guest carries. `DrawImage` of a BOOPSI image (`Depth` -1) loads the library too.

### 16.5 The rest of what MUI programs need, in the stop line's order

Each found by running the program, fixed, run again (step (c)'s rule; the order is not known before the run). What
MUI is known to reach (OpenMUI's sources and the knowledge base's note on its start, `zune-on-os3.md`):
- **exec/dos**: `MakeLibrary` (bres.c's, in exec's table), `AllocAbs` (answers 0: no absolute memory in a guest),
  `GetProgramName`, and whatever comes next.
- **utility**: hooks and tag lists in full: `CallHookPkt` (there), `NextTagItem`, `FindTagItem`, `GetTagData`,
  `TagInArray`, `FilterTagItems`, `MapTags`, `CloneTagItems`, `FreeTagItems`, `RefreshTagItemClones`, `AllocateTagItems`,
  `PackBoolTags`, `FilterTagChanges`, `ApplyTagChanges`, the named objects only if reached.
- **graphics**: `ObtainPen`/`ReleasePen` (a shared pen: the desktop's nearest colour, as `ObtainBestPenA`; an exclusive
  one -1, as on a full Workbench screen), `AllocBitMap`/`FreeBitMap` (planar, any memory, `BMF_CLEAR`, a friend
  bitmap's depth and layout), `BltMaskBitMapRastPort`, `SetRPAttrsA`/`GetRPAttrsA`, `WriteChunkyPixels`/`ReadPixelLine8`
  if reached; **clip regions everywhere**: every drawing path the runtime has (the frame, gadgets, images, text, blits)
  goes through 14.3's clip so a program's `InstallClipRegion` holds for all of it.
- **iffparse.library, commodities.library, workbench.library**: our own small libraries loaded on demand (14.4), as
  far as MUI programs call them: iffparse's DOS streams, `ParseIFF` with `StopChunk`/`PropChunk`/`FindProp`, reading
  and writing chunks (MUI's settings files), `OpenClipboard` answering 0 (the clipboard is the broker's, later);
  commodities' brokers and objects accepted and kept, nothing delivered (hotkeys are the desktop's); workbench's
  `AddAppWindowA`/`AddAppMenuItemA` accepted, `AddAppIconA` refused (0: no icons on the desktop to give back an
  iconified program, so MUI keeps the window open), as section 6.2 planned.
- **rexxsyslib, datatypes, others**: opened as missing unless a program cannot go on without them.

### 16.6 reqtools.library: the bridge test (only if its readme allows a test to fetch it)

Before MUI, `util/libs/ReqToolsUsr.lha`'s readme is read (15.11). If it lets a test fetch it, part e fetches it with
aminet-fetch.sh into the prefix's `SYS:Libs` and our `greq` (C, the NDK's names) calls `rtEZRequestA`; whatever it
stops at is fixed when small. If the licence is not clearly allowing, it is skipped and that is said here.

### 16.7 A free MUI program from Aminet

After OpenMUI's examples: one small MUI program with a free licence read from its readme (candidates looked at first,
the choice and its licence written in 16.13), fetched by aminet-fetch.sh as in step (c). It runs with OpenMUI.

### 16.8 Interface changes (claimed first, docs/frozen-interfaces.md)

No kernel change, no system call, no message: no number is claimed. The guest prefix's layout grows (a file format,
frozen): the built-in `LIBS:` is two folders, the prefix's `SYS/Libs` then `/lib/zine/openmui/Libs` (the OpenMUI
package's place). boopsi.library, iffparse, commodities and workbench in `/lib/zine/libs/` are internal (they ship
with the runtime), not frozen.

### 16.9 Memory, size and protection

- kernel.bin, displayd, zdesk and zine unchanged; the take-over blob unchanged (*as built: no shared file of the blob is
  touched*).
  The runtime grows by the custom gadgets' input, the loader's slot trick and the calls of 16.5: about 3-5 KB. The
  libraries are files, paid for only when opened: boopsi about 12-16 KB, iffparse 3-4 KB, commodities 1-2 KB,
  workbench under 1 KB. OpenMUI's library is about 230 KB (its own figure: `muimaster.library` 234,348 bytes stripped,
  its class files 380 KB on disk, loaded as a program needs them).
- On the stock A1200 + 4 MB fast a MUI guest costs the runtime (151 KB) + OpenMUI (230 KB, about 190 KB a further
  program in OpenMUI's own measurements under AmigaOS) + the program's objects; measured and reported in 16.15 with
  free memory with HelloZune open.
- Memory protection: nothing new (a library is the guest's own memory); part `e`'s programs also run in part `m` on
  the 68040 with protection; mmu-test and dpy-mmu-test unchanged.

### 16.10 Tests

- **`gboopsi`** (ours, in C like ggad): makes a class on `rootclass` (its own dispatcher, instance data at the right
  offset, `OM_SET`/`OM_GET`, a subclass of it), an `icclass` target with `ICA_MAP`, a `modelclass` broadcast,
  `frameiclass` and `sysiclass` images drawn (pixels read back from its canvas), a `buttongclass` and a `propgclass`
  in its window (clicked and dragged by the test: `IDCMP_GADGETUP`, `IDCMP_IDCMPUPDATE` with `PGA_Top`), a custom
  gadget class of its own on `gadgetclass` (`GM_RENDER`, `GM_HANDLEINPUT`), `FreeClass` refusing a class with objects;
  utility's tag calls; one line per check.
- **`tools/zine-guest-test.sh` part `e`** (the stock A1200 + 4 MB fast, at stock speed for its screenshots, registered
  in check.sh's SPLIT): OpenMUI built and installed in `/lib/zine/openmui`; boopsi.library loaded on demand (the
  guest's line) and never by ggad (part b's run); gboopsi's lines; HelloZune: its window shown (a true-size screenshot,
  pixels of the button's frame and text), a click on the button, closed by its close gadget (status 0); Notify, HGroup
  and VGroup open and close; the Aminet MUI program; a muimaster.library in the prefix's `SYS:Libs` (a small test
  library of ours with that name, not MUI 3.8) chosen before OpenMUI; free memory with HelloZune open. Part `m`:
  gboopsi and HelloZune with protection. Screenshots true-size in `~/.cache/zd57e/shots/` (`ZD57_SHOTS`).
- **The regression list** of step (d).

### 16.11 Order of work and the cut line

1. The frozen entry (its own commit); the review of this plan; `tools/openmui-build.sh` and part e's frame.
2. boopsi.library's core and the root class, the slot loader; the custom gadgets' input in the runtime; `gboopsi`'s
   core checks (8-10 h).
3. HelloZune by the stop line: everything it stops at until its window shows and its button and close gadget work
   (8-12 h). **This is the minimum** the task names; the branch is merge-ready here.
4. The other public classes (icclass/modelclass, image classes, gadget classes, propgclass with the shared knob code,
   groupgclass, strgclass), gboopsi's checks for each (6-8 h).
5. Notify/HGroup/VGroup, the Aminet MUI program, iffparse/commodities/workbench as far as they ask; reqtools (6-8 h).
In all about 30-40 hours. At about 35 hours the work stops at a clean, merge-ready point after item 3 at least, and
what is not done is listed in 16.16 for part 2.

*16.1-16.11 written 2026-12-07 from main `8def84d` (the code read there), the intuition, utility and commodities
autodocs, the RKRM Libraries manual's BOOPSI chapter and Appendix B, the NDK 3.2's names and numbers, OpenMUI's own
sources (its repository, read freely: the partner's project) and HelloZune's probe runs; nothing of AmigaOS's code.*

### 16.12 The review (2026-12-07), and what was done with each finding

One independent review of 16.1-16.11 (a model of the sonnet class, given the note, the code and OpenMUI's sources).
It checked the IClass and object layouts against the NDK, the intuition LVOs against intuition_lib.fd, and that what
OpenMUI's library opens at its start exists. Taken into the code as follows (these lines win over 16.1-16.11):

| Finding | Done |
|---|---|
| 1: class methods run inside `gx_pump`, on whichever task polls; a method that waits re-enters the pump | the pump does not nest: a `GetMsg`/`Wait` inside a method (or anything event() calls) replies due timers and leaves the desktop's events for later |
| 2a: the slot loader's registers | every register saved around the load; the call continues into the patched slot with the program's registers |
| 2b: a slot's old contents called through a pointer (a `SetFunction` answer) | the stub checks that its return address is one of the 17 slots of intuition's table, else stops with a line |
| 2c: recursion while loading | marked loaded before the library starts; the library's own start calls its own functions, never intuition's slots |
| 2d: the loader on a small task's stack | a native library from `LIBS:` (MUI, reqtools: the likely BOOPSI users) loads boopsi.library at once, from `OpenLibrary` on the opening task, before its own start runs |
| 2e: the cache | `GUEST_CACHE` after the copy (as planned) |
| 2f: the library's interface to the runtime | a private table given at `zb_setup` (-132): an ABI number (1: a boopsi.library of another runtime is refused with a line), IDCMPUPDATE's post, a GadgetInfo for a window's gadget, the public screen's DrawInfo; they ship in one package |
| 3: notification | gadgetclass keeps `ICA_TARGET`/`ICA_MAP` and answers `OM_NOTIFY` as icclass; every gadget notification carries its `GA_ID`; `OPUF_INTERIM` becomes `IEQUALIFIER_REPEAT` in the IDCMPUPDATE message's Qualifier; `ICSPECIAL_CODE` its Code; the `ICM_*LOOP` methods; the tag copy lives in the message's own block, made only after the window's IDCMP test (nothing to leak) |
| 4: the custom gadgets' input | `GM_HITTEST` in list order (a gadget that answers no is passed over), `GM_GOACTIVE`/`GM_HANDLEINPUT` with an InputEvent of class and code (mouse: `SELECTDOWN`, `SELECTUP`, `IECODE_NOBUTTON` for moves; `IECLASS_TIMER` ten times a second while held; `IECLASS_RAWKEY` keys while active), `GMR_VERIFY` -> `GADGETUP` with `*gpi_Termination` and the gadget; `GM_GOINACTIVE` (abort 1) at `RemoveGList`, `CloseWindow` and focus loss; `GMR_NEXTACTIVE`/`PREVACTIVE` end the gadget without activating another (said); the domain the whole window (a GZZ inside's gadgets: the inside); `ObtainGIRPort` a copy of the RastPort |
| 5: calls OpenMUI reaches | the probe's stops and the review's list taken together: exec `AddLibrary`, `RemLibrary`, the shared semaphores (the exclusive ones: one task runs at a time); dos `StartNotify` (FALSE), `EndNotify`, `AllocDosObject`/`FreeDosObject`, `CompareDates`, `SameLock`; graphics `GetAPen`/`GetBPen`/`GetDrMd`, `GetRGB32`, `SetRGB32`/`LoadRGB32`/`SetRGB32CM` (ignored), `SetSoftStyle`/`AskSoftStyle`, `WaitBlit`, `AllocBitMap`/`FreeBitMap`, `ObtainPen`, `SetRPAttrsA`/`GetRPAttrsA`; intuition `ScrollWindowRaster` (a ScrollRaster: the canvas keeps every pixel, so nothing is to be refreshed), `SetWindowPointerA` (accepted), `LockPubScreenList`, `DoubleClick`, `LockIBase`, `ScreenToFront/Back` (accepted); the rest by the stop line as programs reach them |
| 6: `OpenLibrary` of a path; libraries a program adds itself | a name with `:` or `/` is loaded from that path (a relative one in `LIBS:`, as ramlib looks); a library added with `AddLibrary` is found by name in exec's list; `Expunge` is never called (14.4's sentence corrected in 16.13) |
| 7: the 16 memory regions | measured with MUI programs (16.15); grown arenas when the own blocks run out is part 2's if a program hits it |
| 8: the public screen's holes | its ViewPort's size, a ColorMap of the desktop's colours (`cm_Count`), the bar's and menus' borders, its RastPort's text height; `ObtainPen` gives the nearest desktop colour, an exclusive pen -1 (16.5) |
| 9: LIBS: and the `assigns` file | an `assigns` line for `LIBS:` replaces both folders (12.4's rule, now in zine's manual page with the way to keep OpenMUI); the `LIBS:OpenMUI/*.mui` layout is OpenMUI's own and stated in the frozen entry; an Aminet archive's muimaster.library put into `SYS:Libs` by `zine install` shadows OpenMUI by design (said in the manual page) |
| 10: tests | gboopsi checks registers through the loader implicitly (every later call works), the notifications' contents (GA_ID, REPEAT), `FreeClass` refused, an unknown class, `DisposeObject(NULL)`; waits on "window N shown", never sleeps; Esc through RAWKEY closes the MUI programs; a free-memory figure with HelloZune open. A program that `SetFunction`s a slot and a faulting dispatcher under the MMU are not tested (said) |
| 11: estimates, sizes | boopsi.library measured at about 20 KB (16.15) |
| 12: class API details | done as listed (counts, the public list by name, `RemoveClass` in `FreeClass`, a failed `MakeClass` changes no count) |
| 13: OpenMUI's own title gadgets | not used (its default `window_buttons` 0); noted |
| 14: shared drawing; the build script | sysiclass and frameiclass draw in the library (they draw through graphics like any program; the runtime's frame stays the runtime's); the knob's arithmetic is shared (`bprop.h`); strgclass's editing is the library's own (a key's effect is a few lines; ggad.c's string code is bound to its window state). The script refuses to replace a folder it did not make; its variables in docs/README.md |
| 15: memory protection | nothing new; part `m` runs gboopsi and HelloZune with protection on |
| 16: the frozen entry | the `Libs/OpenMUI/` layout and the `assigns` rule added; the runtime-library table is internal (they ship together; the ABI number refuses a mixed `/lib/zine`); section 6.3's `zine install-mui` corrected to point here |

### 16.14 The review of the code (2026-12-07), and what was done

One independent review of the diff (a model of the sonnet class, given the diff and the code; iffparse came after it).
It checked every new LVO and stub register list against the NDK's `.fd` files, the struct offsets and every tag and
constant in boopsi.c against its includes (all right), the slot loader, and that take-over's shared files are untouched.
Its findings:

| Finding | Done |
|---|---|
| 1: `DoGadgetMethodA` wrote the GadgetInfo over OM_SET's tag list | the third long for OM_NEW/SET/NOTIFY/UPDATE, the second for other methods (the autodoc's NOTES); gboopsi checks it with OM_SET |
| 2: `AllocDosObject`'s type numbers | the NDK's: FILEHANDLE 0 (44), EXALLCONTROL 1, FIB 2, STDPKT 3 (68, its Message and DosPacket linked; the answer is the DosPacket: 25.3), CLI 4, RDARGS 5; gboopsi checks a packet |
| 3: `ParseIX` matched key-ups too | down only by default, "upstroke" up only, "-upstroke" both (the commodities autodoc); gboopsi checks Esc down, up, Shift+Esc and "-upstroke" |
| 4, 5: strgclass's buffer | the cursor and the first shown character clamped to the text at every set and key; `STRINGA_MaxChars` kept for a program's own buffer, which is set first whatever the tags' order; our own buffer at most 1,024 (limits.md) |
| 6: boopsi.library loaded for every native library, fatal | loaded early only for muimaster.library and reqtools.library, and a failure there is said at the first BOOPSI call instead; the DrawInfo asked of the runtime each time (the ABI number 2) |
| 7: ColorMap's type | `COLORMAP_TYPE_V39` 2, `cm_vp` the public screen's ViewPort |
| 8: `FreeClass` and the public list | the class leaves the list whether it can be freed or not (the autodoc) |
| 9: `ICA_MAP` drops unmapped tags? | left: the RKRM (Libraries, BOOPSI) says the map translates the IDs it names, nothing about dropping the others; OpenMUI relies on GA_ID staying |
| 10a: `GMR_NEXTACTIVE`/`PREVACTIVE` left the gadget active | they end it (no other gadget activated, limits.md) |
| 10b: a `GMR_REUSE`d event is not given on | left (said in limits.md) |
| 10c: one set of GadgetInfo, InputEvent and RastPort for nested methods | four levels in the arenas, deeper ones refused and said once |
| 10d: `AddGList` sent `GM_LAYOUT` to every gadget | only to the new ones |
| 10e: groupgclass's active member | cleared when it is removed |
| 11: the pump guard stalls a method that waits for desktop input | as designed (16.12) |
| 12a, b: a `SetFunction` on a BOOPSI slot before the first call is lost; the loader's stack | left: no program patches intuition's BOOPSI before using it once; the early load covers MUI and reqtools |
| 12c: 256 tags a notification, silently | said once (limits.md) |
| 13: commodities: `EnqueueCxObj` unordered, a cycle by attaching an object to itself, `CX_ZERO` refused | ordered by priority, cycles refused, types 1-9 |
| 14: `GetRGB32`'s count, fillrectclass's pattern size | at most 256 colours, 2^8 pattern lines |
| 15a: the "never loaded" check passed if ghello did not run | ghello's status 0 checked too |
| 15b: calls untested | gboopsi's `matchix`, `calls` (AllocBitMap, ObtainPen, AllocDosObject, CompareDates, SameLock, GetProgramName) and `gadgetmethod` (DoGadgetMethodA, SetGadgetAttrsA) checks; the aborts are reached by HelloZune's and gboopsi's closes |
| 15c, d: fixed places on the screen; part e needs a cross compiler | they fail loudly; docs/README.md says what part e needs, and without it part e says SKIP |
| 16: docs | `bprop.h` (not a .c, the blob untouched) said in 16.4 and 16.9; the library rule depends on bprop.h; iffparse is in the build now |

### 16.13 As built (2026-12-07, branch d57-stepe, FS-UAE)

Built as 16.2-16.10 and the review's answers (16.12) say, with these details read from the code:
- **What runs**: OpenMUI's tutorial programs HelloZune, Notify, HGroup and VGroup and MUImem 1.1 (Aminet
  `util/wb/MUImem.lha`, Roland Fulde: "MUImem is Freeware", its readme) on the stock A1200 with 4 MB fast: OpenMUI's
  whole library (234 KB, unchanged) from `/lib/zine/openmui/Libs`, its windows centred on the desktop in MUI's look,
  HelloZune's button pressed (MUI's filled, recessed look) and its close gadget, Esc closing the others (MUI's own
  shortcut through commodities' `ParseIX`/`MatchIX`), MUImem's menus in the desktop's bar and its figures from
  `AvailMem`. The probe's list was short: after BOOPSI, HelloZune stopped only at `AddLibrary`, the shared semaphores,
  commodities, `GetRGB32` and `StartNotify` (real since 23.44).
- **Files**: `user/zine/libs/boopsi.c`/`.S` (boopsi.library: the 17 functions and the 14 public classes),
  `libs/commodities.c`/`.S`, `libs/iffparse.c`/`.S` (no clipboard, entry/exit handlers or collections: their slots stop
  as missing calls), `user/zine/gutil.c` (utility's tag calls, guest only), `user/zine/bprop.h` (the knob's
  arithmetic shared by ggad.c and propgclass); in the runtime: the slot loader (guest.c, gstub.S `gx_boopsi`,
  `gx_dometh`), the custom gadgets' input (ggad.c), IDCMPUPDATE (gintui.c), the calls of 16.12's finding 5;
  `tools/openmui-build.sh`, `tools/tests/zine/gboopsi.c`, `gfakemui.S`.
- **reqtools.library: skipped.** `util/libs/ReqToolsUsr.readme` (2.9a) names its copyright holders (Nico François,
  Magnus Holmgren) and states no licence and no permission to redistribute or fetch; by 16.6's rule it is not fetched.
- **Found on the way**: the guest's `AvailMem` read `meminfo`'s longs as totals (they are the free chip and fast RAM
  and two sharing figures), so MUImem showed a negative "in use", and the runtime's "no fast RAM" test looked at the
  wrong long; both now come from `ZINE_INFO` (any process may ask it). An InputEvent in the runtime's bss was refused
  by `RawKeyConvert`'s `TypeOfMem` check (strgclass typed nothing): the gadgets' scratch structures live in the arenas.
  Editing the test script while two parts ran broke both runs' last lines (bash reads its script as it goes): the
  knowledge note's warning, met again.
- **14.4's sentence** "its `Expunge` is called when the guest ends" is not what the code does: nothing is expunged
  (libraries go with the process). Left so (OpenMUI's per-identity bases make an expunge order matter).

### 16.15 Sizes, memory and tests (2026-12-07, FS-UAE)

- **Sizes** (built 2026-12-07): kernel.bin 245,228 bytes (unchanged); zine.blob 146,688 (unchanged: no shared file of
  take-over's touched); zine, displayd and zdesk unchanged; `/lib/zine/guest` 151,260 -> 159,056 bytes (+7,796: the
  custom gadgets' input and GadgetInfo, IDCMPUPDATE, the slot loader, utility's tag calls, the calls of 16.12's finding
  5, the public screen's ViewPort); on demand: boopsi.library 20,912 bytes (more than 16.9's 12-16 KB: fourteen
  classes), commodities.library 3,728, iffparse.library 4,944, each loaded only when a program first uses it (ghello
  loads none: checked). OpenMUI 1.1b4 (its own package, not in Zenix's images): muimaster.library 234,348 bytes
  stripped, its 54 class files 380 KB on disk, loaded as a program needs them (HelloZune: none).
- **Memory** on the stock A1200 with 4 MB fast, the desktop and HelloZune open: chip 1,754 KB and fast 2,409 KB free;
  HelloZune's guest 597 KB (the runtime about 180 KB with its data, OpenMUI's library 234 KB, boopsi, commodities
  and locale 34 KB, the program's MUI objects and its window's canvas the rest); `zine` waiting beside it 66 KB.
- **Tests** (`tools/check.sh`, fast mode; parts c, d and e at stock speed): zine-guest-test all seven parts, 209 checks
  (part e 31: BOOPSI never loaded by ghello and loaded by gboopsi; gboopsi's rootclass, freeclass, icclass, modelclass,
  disposed, unknown, tags, iffparse, matchix, calls, gadgets, frameiclass, sysiclass, gadgetmethod, drawn, freed;
  the button's IDCMPUPDATE with its GA_ID and its GADGETUP, the prop dragged with REPEAT notifications, a gadget class of
  its own, strgclass typed into; HelloZune from OpenMUI's place, its button pressed and let go (pixels), its close
  gadget; Notify, HGroup, VGroup and MUImem closed by Esc; gfakemui chosen before OpenMUI; part m adds gboopsi's checks
  and HelloZune under memory protection on the 68040); zine-test, zine-emu-test, zine-input-test, mmu-test, dpy-test,
  dpy-mmu-test, zdesk-test, mouse-test, screenprefs-test, mounttest, zup-host-test, zpkg-test passed; card-test's
  68030 part stopped twice at FS-UAE's IDE hang ("status d0", the known flake) and passed when run again (14 checks).

### 16.16 Left for part 2

- **The OpenMUI package**: a zpkg package of OpenMUI's build (its own licence, its own version), installing into
  `/lib/zine/openmui`; how it is built (OpenMUI's release archive, or a build machine with the AmigaOS compiler) is the
  partner's choice of where packages of other projects come from.
- **The partner's own MUI 3.8 by hand** (section 9's step (e) row): needs what MUI 3.8 calls beyond OpenMUI, found by
  its stop line; iffparse's entry/exit handlers and collections, the clipboard (a broker, 3.5), workbench.library
  (`AddAppIconA` and iconify: an icon on the desktop to give the window back), datatypes (MUI's images), rexxsyslib (MUI's
  ARexx port), `pointerclass`.
- **Bigger MUI programs from Aminet** (lists with scrollbars in the window's border, register groups, pop-up windows):
  the border scroller gadgets' look and the arrows' repeat are written but untested with a real program; `ScrollWindowRaster`
  for MUI's virtual groups.
- **Memory**: the 16 regions (16.12 finding 7) when a big MUI program allocates many blocks of its own; a figure for
  a second MUI guest (the runtime and OpenMUI paid again: ZEX2 or a shared OpenMUI later).
- From 16.12/16.14 left on purpose: a REUSE'd press given on, NEXT/PREVACTIVE activating the next gadget, a
  `SetFunction` on a BOOPSI slot before its first call, the loader on a small task's stack for libraries other than MUI
  and reqtools, a faulting dispatcher under the MMU and a `SetFunction`ing program as tests.
- reqtools: only if its licence is made clear (16.13).

## 17. Step (e), part 2 (2026-12-08): the OpenMUI package, bigger MUI programs, what MUI 3.8 needs

The plan for the second half of step (e), built on branch `d57-stepf` from main `5352a9d` (part 1 merged). It takes
16.16's list in the partner's order (the task of 2026-12-08). Where it differs from section 16 it wins; 16.1-16.16
stay as built. *Proposed* until 17.12 says what was built. Stop line: about 30 hours; the current item is finished
and the rest written into 17.14.

### 17.1 What the partner sees

`zpkg -S openmui` installs OpenMUI (its own package, its own licence) and every MUI program finds it; without it
`zine` says which package is missing when a program opens `muimaster.library`. MUI programs with lists, register
pages, scroll bars in the window's border, virtual groups and string gadgets work: OpenMUI's own preferences editor
and its screen inspector, ToDo and MUIMine from Aminet. A MUI program iconified (MUI's iconify, `MUIA_Application_
Iconified`) leaves a small icon window on the desktop; a double-click on it brings the program back. A user who copies
their own MUI 3.8 into the prefix by hand finds the libraries MUI 3.8 opens beyond OpenMUI's (17.6).

### 17.2 The package `openmui` (the partner's decision of 2026-12-08)

- **Built in the release flow**: the Makefile's `$(BUILD)/pkg/list` (what `mkrepo.py add` and every release reads)
  first runs `tools/openmui-build.sh --package $(BUILD)/openmui` (the pinned commit, stripped; 16.2), then
  `tools/mkzup.py packages` makes the package `openmui` from that folder beside the system's packages. Without the
  AmigaOS cross compiler or OpenMUI's source (no clone at hand and no network) the rule says so on one line
  (`pkg/list: the optional package openmui is left out: REASON`) and the list is made without it; `ZENIX_OPENMUI=0`
  leaves it out on purpose (said the same way). The script's exit status tells "not available" (2) from "the build
  failed" (1): a failed build of an available OpenMUI stops `make` (a release must not lose the package by accident).
- **What it holds** (mkzup.py's `openmui_package`): `/lib/zine/openmui/Libs/muimaster.library`, `/lib/zine/openmui/
  Libs/OpenMUI/*.mui` (16.2's place, frozen there), `/usr/share/licenses/openmui` (OpenMUI's `LICENSE`, the AROS Public
  License 1.1, and its `LEGAL`'s LGPL note as `openmui-legal`); no examples. `depends zine`; its `desc` names OpenMUI's
  version. Version: the build's, as every package (mkrepo's 3.4 rule: a new pool file only when its files change).
  Not in any image's database (mkroot's `installdb` takes only packages whose files are on the image) and not in the
  base group; `zup-host-test`'s count of an image's packages leaves it out as it leaves out `zpkg-new`.
- **Signed and listed like the others**: nothing special in `mkrepo.py` (it reads `pkg/list`); `zpkg-test`'s repo
  part gains a check that a build with the package lists and signs it and one without does not.
- **zine's word**: `OpenLibrary("muimaster.library")` finding neither the prefix's nor the package's copy says once
  "muimaster.library: not found (zpkg -S openmui installs OpenMUI)".
- **Test**: part `g` (17.10) installs the package with `zpkg -U` (a package bundle of `$B/pkg/openmui`, signed with
  the TEST key, as zpkg-emu-test does), then runs HelloZune from it; part `e` keeps copying the build (its checks
  stay as they are).

### 17.3 Bigger MUI programs

By the stop line, one program at a time (step (c)'s rule), in this order:
1. **`gmui`, ours** (C against OpenMUI's headers, built at test time by `openmui-build.sh --prog`, never shipped): one
   window with a `Register` group of three pages; page 1 a `Listview` of a `List` (60 lines, multi-select off) with
   its scroll bar, page 2 a `Scrollgroup` with `MUIA_Scrollgroup_UseWinBorder` (the window's border scrollers) around a
   `Virtgroup` bigger than the window, page 3 two `String` gadgets (one with `MUIA_String_Accept` digits); a button
   that iconifies the application. Every notification (the active line, the page, the virtual group's left/top, the
   string's contents at Return) printed on its output, so the test checks lines, not only pixels. Each stop met is
   fixed in the runtime.
2. **OpenMUI's own programs**: its preferences editor `Prefs/OpenMUI` (a list of pages, cycle gadgets, sliders,
   pop-ups, string gadgets) and `PSI` (the public screen inspector: lists), built by `openmui-build.sh` with the rest.
   Shown, a page changed by a click in its list, closed.
3. **Aminet, at most two** (readmes read first, 17.9): **ToDo 1.0** (`util/misc/ToDo.lha`: "This program is public
   domain: do what you like with it", its guide; Register, List, String, check marks, a commodity) and **MUIMine 1.2**
   (`game/think/MUIMine.lha`: "can be redistributed without permission" unmodified, freeware, its doc file; custom
   classes drawing images). Fetched by aminet-fetch.sh, pinned by SHA-256, never committed.

What these are known to reach beyond part 1 (OpenMUI's sources): the window's border gadgets as BOOPSI prop and
button gadgets with `GACT_RIGHTBORDER`/`BOTTOMBORDER` and `GFLG_REL*` (16.16: written, untested), `ScrollWindowRaster`
(virtual groups), `MUIA_Window_ActiveObject` and the TAB cycle (17.7), class files loaded by `LoadSeg` from
`LIBS:OpenMUI` while the program runs (17.4's regions), `OpenClipboard` for the string's cut and paste (17.6).

### 17.4 Memory: the 16 regions, a second MUI guest

- **The trap** (read from gexec.c and guest.c, before measuring): the arenas (10) and the big blocks of their own (6)
  together take all 16 of the process's regions, and `LoadSeg` reads the file into one more region for a moment. A MUI
  program that loads a class file after its arenas and own blocks are all taken fails to load it.
- **Measured first**: `ZINE_GDEBUG` says at the guest's end the most regions held at once (arenas, own blocks, the
  loader's) and the biggest arena step reached; parts e and g print it for every MUI program.
- **The fix** (whatever the figures say, the trap is real): one pool of 15 slots for arenas and own blocks together
  (the 16th kept free for the loader's moment and the runtime's own needs); a big block for which no slot is free goes
  into a new arena of its size when one slot is left, else into the arenas' free space when it fits, else fails as on
  a full Amiga (said once, as now). The loader reads the file into a region only when one is free, else into the
  guest's own memory (`AllocMem`, freed at once). No change for small programs (the arena steps are the same).
- **A second MUI guest**: HelloZune and gmui running at once on the stock A1200 + 4 MB fast; free chip and fast RAM
  with one, with two (the runtime and OpenMUI paid again: no sharing between guests yet, ZEX2's question), recorded in
  17.13.

### 17.5 workbench.library (iconify) on demand

`/lib/zine/libs/workbench.library` (written from the workbench autodocs and the NDK's names): `AddAppWindowA`,
`RemoveAppWindow`, `AddAppMenuItemA`, `RemoveAppMenuItem` (accepted and kept: the desktop sends no drops or Tools menu
picks yet), `AddAppIconA`/`RemoveAppIcon` and `WBInfo` (answers 0). An AppIcon is **a small borderless window of the
guest** (opened by the library through intuition like any program's: no new protocol, no server change), placed at
the desktop's lower left (the next one to its right), drawn from the DiskObject's image (`DrawImage` of its
GadgetRender, a default box when there is none) with the text under it; a task of the library's waits on its port, and
a double-click (two clicks within `DoubleClick`'s time) puts an `AppMessage` (`AMTYPE_APPICON`, no arguments, the id and
user data given) on the program's port. `RemoveAppIcon` closes the window and ends the task once all icons are gone.
MUI's iconify (OpenMUI's `zune_app_iconify`, MUI 3.8's own) uses exactly this. A program that never iconifies pays
nothing.

### 17.6 What MUI 3.8 opens beyond OpenMUI (for the partner's own copy; never used or opened by us)

From the RKRM/autodocs and what OpenMUI itself reaches in the same places (its lazy libraries, `lazylib.h`), the
libraries a MUI 3.x muimaster.library opens: workbench (17.5), iffparse with clipboard, datatypes, rexxsyslib, and
BOOPSI's `pointerclass`. Each on demand; none is tested with MUI 3.8 (the rule), each by our own `gmui38` test program
(C, the NDK's names) calling them as the autodocs describe:
- **iffparse.library**: `EntryHandler`/`ExitHandler` (a context node's handler hook called at `IFFPARSE_SCAN` entry
  and exit; `IFF_RETURN2CLIENT` from it ends ParseIFF with that code), `CollectionChunk`/`FindCollection` (every
  instance of a chunk kept in a chain, newest first, freed with its context), `OpenClipboard`/`CloseClipboard` and
  `InitIFFasClip` (the stream on clipboard.device's unit), `StoreItemInContext`, `StoreLocalItem` as far as they are
  reached.
- **clipboard.device on demand** (`/lib/zine/libs/clipboard.device`, the runtime's first device from a file: OpenDevice
  loads it by the libraries' loader and sends `BeginIO`/`AbortIO` to it): `CMD_READ`, `CMD_WRITE`, `CMD_UPDATE`,
  `CBD_POST` (answered at once: the data is written), `CBD_CURRENTREADID`/`CURRENTWRITEID`, `CBD_CHANGEHOOK` (kept,
  called after an update). Each unit (0-255) is the file `CLIPS:N` as AmigaOS keeps it; `CLIPS:` is a new built-in
  assign to T:'s `Clipboards` folder (`RAM:Clipboards` on AmigaOS): shared by the user's guests, gone at the restart
  as RAM: is. The desktop's own clipboard (a broker, 3.5) is later; this one already works between Amiga programs.
- **datatypes.library on demand** (basics): `NewDTObjectA` for a picture (ILBM only: its `BMHD`, `CMAP`, `BODY` with
  ByteRun1, `CAMG`; anything else answers 0 with `ERROR_OBJECT_WRONG_TYPE`, as for a file no datatype knows),
  `DisposeDTObject`, `GetDTAttrsA`/`SetDTAttrsA`, `DoDTMethodA` (`DTM_PROCLAYOUT`, `DTM_FRAMEBOX`), `ObtainDataTypeA`/
  `ReleaseDataType` (the ILBM descriptor only), `GetDTString`; the object a BOOPSI object of a private
  `picture.datatype`-like class made on boopsi.library (`PDTA_BitMap`, `PDTA_DestBitMap` after layout, `PDTA_ColorRegisters`,
  `PDTA_CRegs`, `PDTA_NumColors`, `PDTA_ModeID`, `PDTA_Screen`, `PDTA_Remap` (the desktop's nearest colours, as
  `ObtainBestPenA`), `DTA_NominalHoriz/Vert`, `PDTA_BitMapHeader`). MUI's picture image specs and MUIMine's images
  (if it uses datatypes) use exactly these.
- **rexxsyslib.library on demand** (a stub with real argstrings): `CreateArgstring`, `DeleteArgstring`,
  `LengthArgstring`, `CreateRexxMsg`, `DeleteRexxMsg`, `ClearRexxMsg`, `FillRexxMsg`, `IsRexxMsg`, `LockRexxBase`/
  `UnlockRexxBase`; no ARexx interpreter (a program's port exists, nobody sends to it; `RexxMast` is not there).
- **`pointerclass`** in boopsi.library (`POINTERA_BitMap`, `XOffset`, `YOffset`, `WordWidth`, `XResolution`,
  `YResolution` kept; `SetWindowPointerA` with it accepted as before: the desktop's pointer stays).
- **The manual page** says what a user copying MUI 3.8 in needs (`MUI:` assign, the key file is theirs) and that
  these libraries are there.

### 17.7 Part 1's deliberate gaps (cheap ones)

- **`GMR_REUSE` handed over**: the event that ended a custom gadget with `GMR_REUSE` is given to the window again
  (another gadget's hit test, the frame, or the program's IDCMP), as Intuition does; once only (no loop).
- **`GMR_NEXTACTIVE`/`PREVACTIVE`**: the next (previous) gadget in the window's list with `GFLG_TABCYCLE` is activated
  (a string gadget: the cursor in it; a custom gadget: `GM_GOACTIVE`), wrapping round; none with the flag: none.
- **`SetFunction` on a BOOPSI slot before its first call**: `SetFunction` on intuition's base at one of the 17 slots
  loads boopsi.library first, so the program's patch replaces the real vector and its answer (the old one) works.

### 17.8 Interface changes (claimed first; docs/frozen-interfaces.md)

No kernel change, no system call, no message, no display protocol: nothing claimed in claims.md. Frozen (growth): the
package `openmui` (its name and the paths of 17.2 under 16.2's place); the built-in assign `CLIPS:` (T:'s
`Clipboards`, unit files named by number). Internal (ship with the runtime): workbench.library, datatypes.library,
rexxsyslib.library, clipboard.device in `/lib/zine/libs`, the private picture class, boopsi.library's ABI.

### 17.9 Licences of what tests fetch (read from each archive's own documents, 2026-12-08)

- OpenMUI: AROS Public License 1.1 (parts LGPL 2.1): built from its repository at a pinned commit, a separate package.
- ToDo 1.0 (Renaud Schweingruber, `util/misc/ToDo.lha`): its guide, "This program is public domain: do what you like
  with it."
- MUIMine 1.2 (Geoffrey Whaite, `game/think/MUIMine.lha`): its doc, "The MUIMine archive can be redistributed without
  permission" (unmodified, no charge), "MUIMine is freeware".
- MUIMem 1.1 (part 1): freeware.

### 17.10 Tests

- **zine-guest-test part `g`** (new, the stock A1200 + 4 MB fast, at stock speed for its screenshots, registered in
  check.sh's SPLIT): the package installed by `zpkg -U` and HelloZune run from it; gmui: each page (clicks on the
  register's tabs), a line of the list chosen by a click and by the scroll bar, the virtual group scrolled by the
  window's border scroller, text typed into both strings (the digits-only one refusing a letter), TAB moving to the
  next gadget, iconified by its button and brought back by a double-click on its icon window; OpenMUI's preferences
  editor and PSI shown and closed; ToDo (a task typed and added, its check mark ticked, the Done page) and MUIMine
  shown and closed; gmui38's lines (iffparse handlers and collections, the clipboard written and read back by a
  second guest, a datatypes picture from an ILBM the test makes, rexxsyslib, pointerclass, workbench's AppIcon and
  its double-click); the regions' figures; free memory with one and two MUI guests. True-size screenshots of every new
  program in `~/.cache/zd57f/shots/` (`ZD57_SHOTS`).
- **gboopsi** gains: `SetFunction` on a BOOPSI slot before the first call, `GMR_REUSE` handed over and
  `GMR_NEXTACTIVE` activating the next gadget (its own gadget class answering them).
- **zpkg-test repo**: a build with the openmui package lists and signs it. **zup-host-test**: its counts leave it out.
- The regression list: zine-guest-test's other parts, zine-test, zine-emu-test, dpy-test, zdesk-test, zup-host-test,
  zpkg-test.

### 17.11 Order of work and the cut line

1. This plan, its review (17.12), the frozen entries; the package (17.2) and part g's frame with the zpkg install (4 h).
2. gmui and the stops it meets; the regions figure and the pool fix; the second guest (8-10 h).
3. OpenMUI's prefs and PSI, ToDo, MUIMine by the stop line (5-7 h).
4. workbench.library and iconify; rexxsyslib; pointerclass; iffparse's handlers and collections; clipboard.device;
   datatypes basics; gmui38 (8-10 h).
5. The three gaps (2 h); docs, sizes, the code review, the full regression list.
About 30 hours; at the stop line the current item is finished and the rest listed in 17.14.

### 17.12 The plan's own review (2026-12-08), and what changed

Read again against the code (gexec.c, gintui.c, gtimer.c, mkzup.py, mkroot.sh, zup-host-test.sh) before building;
these lines win over 17.1-17.11:

| Finding | Done |
|---|---|
| 1: an AppIcon's task would keep the guest alive after the program ends (a guest lives while a task does, 14.5) | no task: the icon window's port is a `PA_SOFTINT` port (exec's soft interrupt port, which guest mode took as `PA_IGNORE`): `PutMsg` on it calls the interrupt's code (a1 `is_Data`, a5 `is_Code`), which may `PutMsg`/`ReplyMsg` and never waits, as on AmigaOS. The window shares that port (the RKRM's shared-port idiom: `IDCMP` 0 at the open, `UserPort` set, then `ModifyIDCMP`) |
| 2: part g alone would pass the 30-minute limit of a stock-speed run | two parts: `g` (the package, gmui, iconify, the regions, two guests) and `h` (OpenMUI's prefs and PSI, ToDo, MUIMine, gmui38); both in check.sh's SPLIT |
| 3: a failed OpenMUI build stopping `make` stops every test build too | kept (a release must not lose the package silently); `ZENIX_OPENMUI=0` leaves it out on purpose, said on the line; the cache keeps a good build, so only a changed pin builds again |
| 4: the Makefile is a shared file (CLAUDE.md) | its change (the pkg/list rule, the new libraries in GUESTLIBS) is one small commit of its own, first, to be merged first |
| 5: memory protection | part m adds gmui shown and closed on the 68040 with protection (the border gadgets and class files loaded at run time) |
| 6: the loader's region | measured by the same figure (17.4); the fallback into the guest's memory only when no region is free |

### 17.13 As built (2026-12-08, branch d57-stepf, FS-UAE)

Built as 17.2-17.10 and the review's answers (17.12) say, with these details read from the code:
- **The package**: `make` makes `openmui` in every `pkg/list` when the AmigaOS compiler and OpenMUI's source are at
  hand (289,245 bytes of tar.gz: `muimaster.library` 234,348 bytes and 54 class files, 656 KB installed); without
  them one line says so (`pkg/list: the optional package openmui is left out: openmui-build: no AmigaOS cross
  compiler ...`). Its `desc` names OpenMUI's version (`VERSION` of its source); it takes `utils` and `man` as every
  package outside the base group (D22 8.4.4: zup-host-test's split moves an old one-piece system over family by
  family, and refused it without). Part g installs it with `zpkg -U` and runs HelloZune
  from it.
- **What ran, found by the stop line**: gmui (ours) on the first try; OpenMUI's preferences editor stopped at dos
  `GetDeviceProc` (it walks `LIBS:`'s folders for MUI classes) and `MatchFirst`; ToDo at graphics `TextFit`; MUIMine
  at exec `StackSwap`, and after it shows only its own requester "Could not open Mine Field Window" (17.14). PSI
  needs `muiscreen.library` (OpenMUI's, not in the package): left out. Each call is written from its autodoc:
  `GetDeviceProc` walks a multi-folder assign (`DVPF_ASSIGN`), `MatchFirst`/`MatchNext`/`MatchEnd` match one folder
  (no `APF_DODIR` recursion), `TextFit` measures with the font's own widths, `StackSwap` swaps the task's bounds and
  stack pointer as take-over's does.
- **Found on the way**: `tools/mkroot.sh` copied only `*.library` into `/lib/zine/libs`, so with clipboard.device
  the image's `zine` package was incomplete and **left out of its package database without a word** (mkroot's
  `installdb` takes only whole packages): `zpkg -U openmui` then refused ("needs zine"). Devices are copied too now.
  Zenix's grep takes no `\|` (the knowledge note says so): part h's first `grep "a\|b" logs` printed nothing; Esc goes
  to the window with the focus, so a second guest is closed by its close gadget. **The true-size pictures stretch the
  lines** below the window's top by about 14% in these runs (MUI's own boxes, which gmui prints, against the
  picture): clicks placed from a picture's lower part landed on other objects (a click meant for the list's scroll
  arrow pressed the Quit button below it, which looked like a wrong hit test until gmui said where MUI had put its
  objects); part g takes its places from gmui's "box" lines. iffparse's `StopOnExit` on a FORM never stopped a `IFFPARSE_SCAN` (only data chunks did): fixed.
- **Found by part g**: an IDCMP message to a `PA_SOFTINT` port woke the port's Interrupt as if it were a task (the
  runtime's IDCMP delivery has its own wake): it now runs the interrupt as `PutMsg` does. A press while a BOOPSI gadget
  was active never reached the frame's gadgets (a close gadget click after `GMR_REUSE` became the program's
  MOUSEBUTTONS): the active gadget now gets the press first, and a reused one goes on to the frame.
- **AppIcons**: OpenMUI's iconify calls `AddAppIconA` with its default icon; the icon window is opened through the
  guest's own intuition (borderless, `WA_RMBTrap`), its port a `PA_SOFTINT` one; `PutMsg` on such a port now calls the
  soft interrupt's code at once (exec's rule for soft interrupts: never wait in it).
- **datatypes**: an object keeps its colour tables in one block sized by its CMAP (a first version kept 3 KB of
  tables in every object and 4 KB in the library's bss: 11,336 -> 7,760 bytes).

### 17.14 Left for later, and why

- **MUIMine's mine field window does not open**: its images load through datatypes.library (the library loads,
  `NewDTObjectA`, `DTM_PROCLAYOUT`, `PDTA_BitMapHeader` and `PDTA_DestBitMap` are what its source asks), and then MUI
  refuses to open its window ("too large for the screen, or invalid graphics files", its own requester). Not found in
  the time of this step; the next look: its window's minimum size against the public screen's, and its custom
  class's `MUIM_AskMinMax` with the cell size from the image's BitMapHeader.
- **Not checked by a test yet**: the AppIcon's double-click bringing the program back (the icon window shows, at the
  desktop's lower left, 40 x 30, and its port's soft interrupt is wired; the test's two clicks there gave no
  `AppMessage`, not traced in this step), and the window's border scrollers moving a virtual group (drawn, their
  gadgets in the border; the test's pointer near the screen's lower edge lands about 10 lines off, so the click is
  not where the test means it). Both are the first things for the next step.
- **PSI** (OpenMUI's public screen inspector) needs `muiscreen.library`; one public screen in guest mode makes it of
  little use: not packaged.
- **ToDo's row buttons** (its up/down arrows per row) draw as black boxes: an image class's look, not chased here.
- **No ARexx**: rexxsyslib's port exists, nobody sends to it. **No deferred clipboard posts** (`CBD_POST` answered at
  once). **AppWindows and AppMenuItems** are kept, nothing is dropped or picked (the desktop would have to send it).
- **Sharing OpenMUI between guests** (ZEX2): a second MUI guest pays the runtime and OpenMUI again (17.15's figures).
- From part 1, still: the loader on a small task's stack for libraries other than MUI and reqtools; a faulting
  dispatcher under the MMU as a test; reqtools (its licence).

### 17.15 Sizes, memory and tests (2026-12-08, FS-UAE)

- **Sizes**: kernel.bin, zine, displayd, zdesk and the take-over blob unchanged; `/lib/zine/guest` 159,056 -> 162,948
  bytes (+3,892: the pool and its figures, the soft interrupt ports, `SetFunction`, `StackSwap`, `GetDeviceProc`,
  `MatchFirst`/`Next`/`End`, `TextFit`, the devices from files, `CLIPS:`, the custom gadgets' REUSE and TAB cycle).
  On demand, each loaded only when a program first uses it: boopsi.library 20,912 -> 21,168 (pointerclass),
  iffparse.library 4,944 -> 6,936 (handlers, collections, the clipboard), new workbench.library 3,500,
  rexxsyslib.library 1,748, datatypes.library 7,760, clipboard.device 2,412. A program using none of them pays
  nothing new (HelloZune loads the same four as in part 1). The package openmui: 289,245 bytes to fetch, 656 KB
  installed, nothing in the base system.
- **Memory** (stock A1200 with 4 MB fast, the desktop running): chip 1,768 KB and fast 3,149 KB free; with gmui
  open 1,722 and 2,342 KB (gmui's guest 695 KB: the runtime, OpenMUI's library and the class files it loaded, its
  objects and canvas); with HelloZune beside it 1,693 and 1,598 KB (the second guest 599 KB: the runtime and OpenMUI
  paid again, no sharing between guests). Two MUI programs fit the 4 MB machine with about 1.6 MB of fast RAM left.
- **Regions** (ZINE_GDEBUG's line at the guest's end): HelloZune at most 4 of 15 (2 big blocks), gmui 5 (1),
  ToDo 5 (1, its biggest arena 128 KB), MUIMine 4 (1), OpenMUI's preferences editor and gmui38 2; far from the
  limit, and no MUI program met it.
- **Tests** (2026-12-08, FS-UAE): zine-guest-test parts a, b, c, d, e, f, g, h and m all passed (part e 34 checks with
  part 2's SetFunction, REUSE and NEXTACTIVE ones; g 11; h 13; m with gmui under protection on the 68040; screenshots
  true-size in `~/.cache/zd57f/shots/`); zine-test, zine-emu-test, dpy-test, zdesk-test, zpkg-test (its repo part with
  the openmui package) and zup-host-test passed through `tools/check.sh`. Part g is about 25 minutes at stock speed.

## 18. Step (g) (2026-12-08): part 2's known gaps closed

The plan for the step after part 2, built on branch `d57-stepg` from main `8d684c5`. It takes 17.14's list and the
older left-over lists (15.15, 16.16) in the partner's order (the task of 2026-12-08). *Proposed* until 18.3 says what
was built. Stop line: about 30 hours; the current item is finished and the rest written into the left-over list.

### 18.1 What the partner sees

An iconified MUI program comes back from its icon on the desktop by a double-click. A MUI window's border scrollers
move its virtual group. MUIMine's mine field opens and can be played. ToDo's row buttons show their arrows. A program
started from the desktop's Amiga menu that stops (a missing call, a crash, a file it cannot find) says so on the
screen, not only in zdesk's output. A crash no longer leaves an install's unpack folder behind for ever. Then, as time
allows: "Install" in the desktop's file view for Amiga archives and programs, the zoom gadget in an Amiga window's
title bar, `GetDefDiskObject`, the font requester's pens and styles; last, console windows (`CON:`/`RAW:`).

### 18.2 Order of work, each proven by a test

1. **The four bugs found by part 2** (17.14): each traced first (ZINE_GDEBUG lines, the program's own lines), then
   fixed in the runtime where the cause is ours, or in the test where it is the test's:
   - the AppIcon's double-click (no `AppMessage` arrives): where the two presses go (the icon window's port, its
     soft interrupt, `DoubleClick`'s times), and the test's pointer near the lower edge (the next item's trap too);
   - the window's border scroller: where the test's pointer lands near the screen's lower edge against where the
     gadget is (the gadget's box said by a ZINE_GDEBUG line, so the test places its click from it, as gmui's boxes),
     and gmui's virtual group's `MUIA_Virtgroup_Left/Top` printed when it moves;
   - MUIMine's "Could not open Mine Field Window": which call answers what (its images' BitMapHeader, `PDTA_DestBitMap`,
     the class's `MUIM_AskMinMax`, the window's minimum against the screen), then the fix;
   - ToDo's row arrows drawn as black boxes: which image class or spec draws them, then the fix.
   Part g gains the double-click (the program back: its window shown again, `gmui: iconified 0`) and the scroller
   (`gmui: virt` lines); part h gains MUIMine's field shown and a cell opened, ToDo's arrows by pixels.
2. **Earlier left-overs**: a program started from the Amiga menu that ends with an error shows it (zdesk already
   shows notices: the guest's last error line handed over, the cheapest way that fits the design is chosen after
   reading zdesk); stale `Work/.inst-PID` folders of a dead process removed at the next `zine install`; "Install" in
   the file view if the file view has a place for an action per file type; the zoom gadget (`WFLG_HASZOOM`, `ZipWindow`
   already works); `GetDefDiskObject` (`ENVARC:Sys/def_*.info`, else built-in defaults); the font requester's pen and
   style gadgets.
3. **Console windows**, if time remains: the design written here first; built only if it fits cleanly (spawn passes
   only descriptors 0-2, so a pty bridge of its own is needed).

No kernel change, system call, message or display protocol is planned; a change found necessary is claimed first
(docs/claims.md) and said here. Every addition stays on demand (the runtime's size said at the end).

### 18.3 As built (2026-12-08, branch d57-stepg, FS-UAE)

Each of the four bugs was traced first (ZINE_GDEBUG's event and message lines, the program's own lines, and a new
call trace, `ZINE_GTRACE`, below); what each turned out to be:
- **The AppIcon's double-click**: the AppMessage did arrive (a run with every event said showed the program back);
  part 2's test had never clicked where the icon is. Found on the way, a real fault: exec's `ReplyMsg` set
  `NT_REPLYMSG` *after* putting the message, so a `PA_SOFTINT` port's code (workbench.library's, run inside the put)
  saw a replied AppMessage as a new one and replied it again, for ever. The type is now set before the message is
  queued, as exec does. The icon itself was a dark box: OpenMUI asks `GetDefDiskObject(WBAPPICON)` and our icon.library
  gave a DiskObject without an image; it now reads `ENV:Sys/def_TYPE.info`, then `ENVARC:`'s (what
  `PutDefDiskObject` writes), else makes a small built-in icon (a window drawn in two planes, 28 x 14). Part g
  double-clicks it, waits for `gmui: iconified 0`, and ends that gmui by its Quit.
- **The border scroller**: not the pointer's place. gmui now prints the window's border gadgets as Intuition has them
  and the arrows were 0 x 0: MUI makes them as `buttongclass` objects with `GA_Image` and no size, and Intuition's
  gadget then takes its image's size; ours kept 0, so nothing could hit them (the prop gadgets beside them, which MUI
  sizes, worked). buttongclass's `OM_NEW` now takes the image's width and height for a gadget given neither (its own
  class only: frbuttonclass sizes from its frame). A click on the right arrow moves the virtual group; MUI moves it
  through its prop object with no notification on `MUIA_Virtgroup_Left`, so gmui prints the group's place when it
  changed (`gmui: virt left N`).
- **MUIMine's "Could not open Mine Field Window"**: the trace showed no `NewDTObjectA` at all: its picture loader
  looks for `PROGDIR:Images/def_MineFieldImage` and the folder is `images`. The guest's paths were found without case
  in their last part only; every part is now (`nocase`: a path that is there as written costs one `lstat` as before;
  a missing part is looked up in the folder before it, same length). The field opens, its counters and face show,
  and part h's click opens cells.
- **ToDo's black arrows**: its row arrows are MUI image buttons, disabled where they cannot move a task; MUI ghosts a
  disabled object with `SetAfPt` and a `RectFill` in the shadow pen, and our `RectFill` ignored area patterns (filled
  solid). `RectFill` (and so the Area fills, which go through it) now draws through `rp_AreaPtrn` (JAM1, JAM2 with
  the background pen, COMPLEMENT), the guest only: take-over's blob is byte for byte the same (compared).
- **The Amiga menu's errors**: zdesk starts an Amiga menu item with its error output on a pipe of its own, passes it
  on to its own error output as it comes (the tests' waits on zdesk's log still see a guest's lines at once) and keeps
  the last 512 bytes; when the program's shell ends with an error, its last lines (at most 6) are shown in a small
  notice window (OK or Return closes it). The pipe is read to its end even after the shell has ended, so a program
  that detached never meets a broken pipe. No change in zine or the guest. (A first version wrote the error output
  into a file instead: part d's waits on zdesk's log then saw nothing.)
- **Stale unpack folders**: `zine install` holds its lock while it works, so any `Work/.inst-N` it finds is a dead
  install's; it removes them before unpacking (said on its output).
- **"Install" in the file view**: an Amiga archive (LhA, LZX: the same first bytes zine install checks) is a kind of
  its own in `files`' opening by type: "Install NAME for Amiga programs? (y/n)", then `zine install` in a terminal
  window that stays until a key (the D48 table grew one row).
- **The zoom gadget**: a window opened with `WA_Zoom` gets `WFLG_HASZOOM` and the gadget left of the depth gadget; a
  click (press and release on it) calls `ZipWindow`.
- **The font requester**: with `FOF_DOFRONTPEN`, `FOF_DOBACKPEN`, `FOF_DOSTYLE`, `FOF_DODRAWMODE` (ASLFO_Flags) it
  shows two GadTools palettes, three check boxes and a cycle gadget between the sample and the buttons; the sample
  is drawn in the chosen pens, style and mode; `ASLFO_InitialFrontPen`/`BackPen`/`Style`/`DrawMode` set the start and
  the answer goes to `fo_FrontPen`, `fo_BackPen`, `fo_DrawMode` and `ta_Style`.
- **`ZINE_GTRACE=lib,lib`** (a debugging aid, found necessary for MUIMine): each named library's `jmp` slots become
  `jsr gx_trace` at its first `OpenLibrary`, the real targets kept in a table of the library's own; every call is said
  with d0, d1, a0, a1 before it runs. Nothing is paid without the variable.

### 18.4 Console windows (the design; not built in this step, and why)

What a program expects: `Open("CON:x/y/w/h/title/options", MODE_NEWFILE)` gives a window that is a file: writes
show text (with the console's CSI sequences), reads give typed lines, edited and echoed by the console (cooked);
`RAW:` (or `SetMode(fh, 1)`, `ACTION_SCREEN_MODE`) gives every key at once with no echo. Today the guest answers
`CON:` and `RAW:` with its own output and input (the shell's terminal, or nothing under the desktop).

The design that fits Zenix: the guest opens a pty pair at the `Open` (`/dev/ptmx`, then the slave), keeps the
slave as the FileHandle's descriptor, and starts `term` on the master. `spawn` passes only descriptors 0-2, so term
needs one small option: `-m` "descriptor 0 is the master of a pty that is already open; start no program" (the
window placed and sized from the `CON:` spec by term's existing `-p X,Y`, `-c`, `-r`, its title from the spec).
`Close` closes the slave; term sees the end and closes its window; a closed window gives the guest's next `Read` 0
(end of file), as a closed console does. Load on demand: the code is paid by the runtime only once a program opens
a console (a few hundred bytes in the guest, a dozen lines in term).

Why not now: the cooked/raw switch. AmigaOS's console edits lines itself, so `CON:` maps onto a pty's cooked mode,
but `RAW:` and `SetMode` need the slave raw, and Zenix sets a terminal's mode only for the caller's controlling
terminal (`SYS_ttymode`); the guest's controlling terminal is its own shell's, and making the console pty its
controlling terminal would take the guest out of its session (Ctrl-C, job control). The clean way is a `TTYC_MODE`
operation of `SYS_ttyctl` on a descriptor (the pty's slave), which is a kernel change: claimed and reviewed on its
own (docs/claims.md), then the guest part above. A `CON:` without `RAW:` alone would be half a feature (shells and
editors switch to raw), so it waits for that.

### 18.5 Left for later

- Console windows (18.4): built in section 19.
- **PSI** needs `muiscreen.library` (not packaged; one public screen makes it of little use).
- **No ARexx**, no deferred clipboard posts, AppWindows and AppMenuItems kept but never used (17.14, unchanged).
- **Sharing OpenMUI between guests** (ZEX2), the loader on a small task's stack for libraries other than MUI and
  reqtools, a faulting dispatcher under the MMU as a test, reqtools (its licence) (17.14, unchanged).
- **The font requester**: `ASLFO_ModeList` (a program's own names for the draw modes) and the pen lists
  (`ASLFO_FrontPens`, `ASLFO_MaxFrontPen`) are not read; palettes show at most 16 colours.
- **asl's hooks and sorting options** (15.15, unchanged).
- The true-size pictures of these runs are sometimes shifted by a few lines (the cage rig's picture against its
  colour columns); clicks are placed from the programs' own lines (gmui's boxes and border gadgets, the guest's
  window lines), never from the pictures.

### 18.6 The review of the code (2026-12-08), and what was done

One independent review of the diff (given the diff and the code, not this note). Its findings:

| Finding | Done |
|---|---|
| 1: zdesk's general reap (any child) could take an Amiga menu program's status between its own check and the general one; a later pid's reuse could even give it another child's | the programs `run()` starts are reaped by their pids; the general reap runs only while no Amiga menu program is watched |
| 2: the notice kept the last 6 lines by newlines, then cut long ones, so cut pieces could push the reason out | every line cut first, the last 6 pieces kept |
| 3: the area pattern applied to every `RectFill` on the window's RastPort, the runtime's own frame, gadgets, `EraseRect` and `ScrollRaster`'s strips too | only the program's `RectFill` and Area fills go through the pattern (`c_RectFillPat`); the runtime's drawing stays solid, as Intuition's own RastPorts are |
| 4: `ZINE_GTRACE` ending in a comma (or empty) traced every library | the names compared whole, an empty one matching nothing |
| 5: `nocase` did an `lstat` per part for every missing file (a new file's `Open`) | the folder checked first: only when it is not there as written are its parts looked up |
| 6: zdesk read a program's error pipe for as long as it had data | at most 2 KB a turn |
| 7: the font requester's sample left the window's back pen and draw mode changed, and drew a style the program had not asked gadgets for | both put back; the style only with `FOF_DOSTYLE` |
| 8: the "a cut first line" test looked at the length after trimming | the buffer's fullness taken before trimming |
| 9: an untracked development copy of the test script in tools/ | removed |
| 10: draw modes with INVERSVID shown as "Text" while answered otherwise | the cycle shows `mode & 3`; a change keeps INVERSVID |

### 18.7 Sizes, memory and tests (2026-12-08, FS-UAE)

- **Sizes** (main `8d684c5` against this branch, the same `DIWV=0x38` build): kernel.bin, zine, displayd and the
  take-over blob unchanged (the blob compared byte for byte: the pattern fill is the guest's only); `/lib/zine/guest`
  163,000 -> 164,676 bytes (+1,676: the trace, the path's parts without case, the patterned fill, the zoom gadget,
  ReplyMsg's order); zdesk 50,216 -> 53,412 (+3,196: the notice window, the menu programs' pipes, reaping by pid; its
  buffers are allocated only while an Amiga menu program runs); files 44,360 -> 44,680 (+320); `/lib/zine/prefix`
  24,956 -> 25,288 (+332). On demand, each loaded only when a program first uses it: asl.library 12,772 -> 14,020
  (the font requester's options), icon.library 5,420 -> 5,772 (GetDefDiskObject), boopsi.library 21,168 -> 21,248;
  workbench.library unchanged. A program using none of these pays nothing new.
- **Memory** (stock A1200 with 4 MB fast, the desktop running, part g): chip 1,768 KB and fast 3,146 KB free; with
  gmui 1,722 and 2,337 KB; with HelloZune beside it 1,693 and 1,591 KB (part 2: 3,149, 2,342, 1,598: the same within
  a few KB). Regions at most: OpenMUI's preferences editor 8 of 15, gmui and ToDo 5, MUIMine and HelloZune 4.
- **Tests** (2026-12-08, FS-UAE, `tools/check.sh` in fast mode, the guest parts at stock speed): zine-guest-test all
  nine parts, 247 checks, none skipped (part d 32 with the notice, Install in the file view, the stale folder, the
  zoom gadget and the font requester's options; part g with the AppIcon's double-click and the border scroller; part
  h with MUIMine's field and a cell opened and ToDo's ghosted arrows; part m with gmui under protection), zine-test,
  zine-emu-test, dpy-test, zdesk-test, zup-host-test, zpkg-test and files-test passed. True-size pictures in
  `~/.cache/zd57g/shots/`.

## 19. Console windows (2026-12-08): `CON:` and `RAW:` as terminal windows on the desktop

The plan for 18.4's console windows, built on branch `d57-steph` from main `b7da75b`. *Proposed* until 19.9 says
what was built. Stop line: about 25 hours.

### 19.1 What the partner sees

An Amiga program that opens `CON:x/y/w/h/Title/options` (or `RAW:`) gets a terminal window on the desktop, placed and
sized from the spec, with its title; what it writes shows there (its CSI sequences, the 8-bit `0x9B` too, its
Latin-1 letters), and what is typed there is what it reads: a line edited by the console in `CON:` (Backspace,
Ctrl-X, Ctrl-U, Return), every key at once in `RAW:` or after `SetMode(fh, 1)`, the arrows and function keys as
AmigaOS sends them (`CSI A`, `CSI 0~`). Ctrl-C, D, E, F are the program's break signals, as in an Amiga console.
`WaitForChar` waits for a key with a time limit. The window goes when the program closes it; `WAIT` keeps it until
its close gadget; `AUTO` opens it at the first read or write (and again after it was closed). A CLI program started
from the desktop's Amiga menu (no shell, so no terminal) gets one such window for `Input()` and `Output()`, opened
only when it reads or writes.

### 19.2 The kernel change: `SYS_ttyctl`'s op 5 `TTYC_MODE` (claimed in docs/claims.md first)

Why: the console window's pty must be raw (19.4: the guest is the console and edits lines itself), and the guest
cannot use `SYS_ttymode`: that sets only the caller's controlling terminal, the guest's shell's (making the pty its
controlling terminal would take the guest out of its shell's session: Ctrl-C and job control). The smallest change
that fits the existing interface is one more `SYS_ttyctl` op, which already names a terminal by a descriptor:

- `TTYC_MODE` 5: `sys_ttyctl(fd, TTYC_MODE, mode)`, mode the `TTY_*` bits (`TTY_RAW` 1, `TTY_NOSIG` 2, frozen) set on
  the terminal of `fd`, which must be a pty's **slave**; the answer is the mode it had (0..3). -EINVAL for other
  bits, for a pty's master (the mode is the slave's line discipline) and for a console (consoles keep `SYS_ttymode`
  on the caller's own: a descriptor of another console must not change the keys of whoever sits there); -EIO for a
  pty that is gone or hung up; -ENOTTY, -EBADF as for every op. Anyone holding the slave descriptor may do it (as
  `SYS_ttymode` for anyone on the terminal): it already reads that terminal's input.
- Inside, it is `tty_setmode(N, mode, caller)` as `SYS_ttymode` does, so the rules stay one: the half-typed line is
  kept when switching to raw, and the mode goes back to cooked when the caller ends (`tty_release`, the mode's
  owner).
- Frozen from here (docs/frozen-interfaces.md, D20 7.2's entry): the op number and its meaning. Old kernels answer
  -EINVAL for op 5; the runtime ships with the kernel, and the guest says it once and gives no window.
- Cost: a dozen lines in `kernel/tty.c` (about 60 bytes of kernel.bin).

**The plan's self-review** (before building), and what changed:

| Question | Answer |
|---|---|
| Could the guest do without a kernel change? | Not for raw input: a pty in cooked mode hands over only whole lines and keeps Ctrl-C to itself (with nobody in the pty's foreground it is lost). Opening the pty as the controlling terminal is wrong (above). |
| Why only a slave? | On Linux `tcsetattr` works on either end, but Zenix keeps one line discipline per pty, the slave's; a master holder setting it would be a second way to the same thing. A console by descriptor would let a process with an inherited console descriptor switch someone else's console raw: refused. |
| Should it answer the old mode (a "get")? | Yes: a program can put it back without a second op; no "ask only" value (a set to the answer gives a get when needed). |
| Who owns the mode when the caller ends? | As `SYS_ttymode`: `tty_release(pid)` sets it back to cooked. A guest that dies leaves no raw pty behind, and the pty is freed when its last holder goes anyway. |
| Does anything else change meaning? | No: ops 1-4, `SYS_ttymode`, `SYS_ttyinfo` as before; the new op is where old callers got -EINVAL. |

### 19.3 The bridge: a pty pair the guest opens, `term -m`

`spawn` passes only descriptors 0-2, so the window cannot be given a descriptor 3. The guest opens `/dev/ptmx` (the
master) and the slave (`/dev/pts/N`, N from the master's `st_ino`: `PTY_MINO` 0x100 + N), sets the slave raw
(`TTYC_MODE`, `TTY_RAW | TTY_NOSIG`) and its size (`TTYC_SWINSZ`, from the spec), and spawns `/bin/term` with the
**master as its descriptor 0** (stdio `{ master, -1, -1 }`: its 1 and 2 stay the guest's, so term's own errors go
where the guest's go). term's new option `-m`: "descriptor 0 is the master of a pty already open: start no program,
show it"; `-t TITLE` the window's title; the place and size from the existing `-p X,Y`, `-c`, `-r`; `-H` (exists)
for `WAIT`. With `-m` term puts itself in a process group of its own, so the shell's Ctrl-C for the guest's job never
ends the window. The guest closes its master right after the spawn and keeps only the slave (one descriptor a
console of its 16).

The end, both ways, uses only the pty's existing rules (D20 7.2): the guest's `Close` closes the slave; with no
slave open term's read gives -EIO and term closes the window (with `-H` it stays until a key or the close gadget).
The window's close gadget ends term, its master's close hangs the pty up: the guest's next read gives end of file
and its writes -EIO (taken as written, as AmigaOS's console swallows output after the window went); with `AUTO` the
next write opens a new window. The guest reaps its terms (`waitnb`) when it notices one gone, and a term left over
at the guest's end is init's (it ends by itself when the slave closes with the process).

### 19.4 The guest: `zcon.library`, loaded on demand (`user/zine/libs/zcon.c`, private)

AmigaOS's console edits its lines itself (con-handler), so the guest does the same and the pty is always raw: one
place for Amiga semantics, the same for `CON:` and `RAW:`, and Ctrl-C works in both. All of it is a private library
of the runtime, loaded at the first `CON:`/`RAW:` (`lib_file`, as boopsi.library), its half from the runtime given
at its start (`zc_setup`: the display's pump and port, the break signals). The runtime keeps a dozen lines: the
`CON:`/`RAW:` test in `Open`, a `FH_CON` flag in the FileHandle's `fh_Arg2` (its `fh_Args` the console's number), and
the calls in `Read`, `Write`, `Close`, `WaitForChar`, `SetMode`, `IsInteractive` and the idle wait. A program that
opens no console never loads it.

- **The spec**: `CON:x/y/w/h/title/options` and `RAW:`; empty fields allowed (`CON:////T`), missing ones the
  window manager's choice; the title up to 63 bytes; the size in pixels, as AmigaOS's, inside the window's border
  (4 + 18 across, 11 + 2 down) as columns and rows of 8 x 8, clamped to term's 20..80 x 4..32. Options, any case,
  any order: `AUTO`, `WAIT`, `CLOSE`, `NOCLOSE`, `SCREEN name` (accepted: one screen), `WINDOW 0xADDR` (the
  program's own window: 29.27), `INACTIVE`, `NOSIZE`, `NODRAG`, `NODEPTH`, `NOBORDER`, `BACKDROP`, `SIMPLE`,
  `SMART`, `ALT x/y/w/h` (accepted, its four fields skipped).
- **Output**: bytes pass to the slave, with three changes on the way: `0x9B` becomes `ESC [`; Latin-1 bytes 0xA0-0xFF
  become UTF-8 (term draws UTF-8, D28); `CSI 0 SP p` / `CSI SP p` (cursor off, on) become `ESC[?25l` / `ESC[?25h`;
  `CSI 0 SP q` (the window's bounds) is answered on the input as AmigaOS does (`CSI 1;1;ROWS;COLS SP r`, the size
  from `TTYC_GWINSZ`); the other sequences pass unchanged (the ones Amiga programs use are VT100's: cursor, erase,
  insert/delete, SGR, its colours as pens: 29.25; term swallows sequences it does not know). A sequence split between writes is kept until its
  end (at most 32 bytes, then passed as it is).
- **Input**: what term sends (UTF-8, VT keys) becomes the Amiga's: UTF-8 letters to Latin-1, Backspace (DEL) to 8,
  `ESC[3~` (Del) to 127, the arrows to `CSI A..D`, Shift+arrows to `CSI T`, `CSI S`, `CSI SP A`, `CSI SP @`, F1-F10
  to `CSI 0~`..`CSI 9~` (shifted `CSI 10~`..), Help to `CSI ?~`, Shift+Tab to `CSI Z`, `ESC[r;cR` (the answer to
  `CSI 6n`) to `CSI r;cR`. Cooked: printable bytes echoed and kept in the line (255 bytes), Backspace, Ctrl-X and
  Ctrl-U edit it, Return ends it (echo CR LF, the line with `\n` to the reader), Ctrl-\ is end of file; keys like the
  arrows are not passed (AmigaDOS Manual: "function keys and cursor keys are not transmitted"). Raw: every byte to
  the reader, nothing echoed. Ctrl-C/D/E/F in both: `SIGBREAKF_CTRL_C..F` to the program (the runtime's break bits,
  folded into its main task as a shell's Ctrl-C), not passed on. Input is taken from the pty whenever the guest
  waits (its idle wait polls the consoles' descriptors with the display's port), and at each console read, write and
  `WaitForChar`, so the echo shows while the program is busy writing, and Ctrl-C reaches a program that only writes.
- **Read**: what is ready (cooked: a whole line, up to the reader's length; raw: the bytes there); none: the guest
  waits on the console and the display (its other windows stay alive), the program's own tasks paused as a `Read`
  blocks today. End of file 0; with `CLOSE`, the close gadget's end in cooked mode answers -1 as the AmigaDOS Manual
  says (raw: 0).
- **`WaitForChar(fh, µs)`** (-204): DOSTRUE when a read would not wait (cooked: a line; raw: a byte), else waits up
  to the time; on a file that is not a console: `poll` on its descriptor (the shell's terminal: a line in cooked).
- **`SetMode(fh, mode)`** (-426): a console: raw (1) or cooked (0), the guest's own discipline, DOSTRUE; the guest's
  shell terminal (its controlling tty): `SYS_ttymode` raw or cooked (given back at the guest's end by the kernel); a
  file: DOSFALSE.
- **A CLI program started from the desktop's Amiga menu**: zdesk sets `ZINE_CONSOLE=window` for the programs of its
  Amiga menu; a CLI guest (`zine -g`) with it gets `Input()` and `Output()` on one console
  `CON:////NAME/AUTO/CLOSE/WAIT` (opened at the first read or write: a program that prints nothing shows nothing; a
  Workbench start has no streams, as on AmigaOS, and its startup code opens its own `CON:`).
- **Limits**: 4 consoles a guest (each a pty of the 8 and a term process); a cooked line 255 bytes; the input kept
  per console 512 bytes (more is left in the pty); no line history, no cursor movement in the line, no copy and
  paste of the console's own, no raw event reports (`CSI n {`), no menus on the console; its packets: 23.7.

### 19.5 term

`-m` (the master on descriptor 0), `-t TITLE`; with `-m` no `TERM`/shell, its own process group, and `-H` keeps the
window after the end as today. About 30 lines; term's size grows by a few hundred bytes.

### 19.6 Tests

- **ptytest** (pty-test): `mode`: a process holding a slave (not its controlling tty) sets raw with `TTYC_MODE`: three
  bytes without a newline readable, no echo, the old mode answered; cooked again: no whole line, nothing readable;
  bad bits, the master, a console: -EINVAL.
- **zine-guest-test part k** (the stock A1200 + 4 MB fast, the desktop): our own `gcon` (tools/tests/zine/gcon.c):
  opens `CON:20/30/400/120/gcon test/CLOSE`, writes text with `0x9B` colours and a Latin-1 letter, asks the bounds
  (`CSI 0 SP q`) and checks the answer, reads a typed line (with a Backspace) and prints it, `SetMode(1)` and reads
  single keys (a letter, an arrow as `CSI A`), `WaitForChar` with nothing typed (0 after its time) and with a key
  (DOSTRUE), Ctrl-C as `SIGBREAKF_CTRL_C`, `RAW:` opened second with `AUTO`, closed; a `WAIT` window that stays after
  the program ends; then the Amiga menu's CLI program (`ZINE_CONSOLE=window`): its `Output()` in a window. Pixels of
  the window's text on a screenshot, the program's own lines for the rest; true-size pictures.
- **A free Aminet console program**, fetched at test time with its SHA-256 pinned, its readme's licence read and said
  here: chosen in the build (19.8); none suitable: said.
- At the end: zine-guest-test (every part, no SKIP), zine-test, zine-emu-test, dpy-test, zdesk-test, mmu-test,
  pty-test, zup-host-test, zpkg-test.

### 19.7 Memory, size, protection

kernel.bin: the op only (about 60 bytes). `/lib/zine/guest`: the glue (a few hundred bytes); `zcon.library` about
3-4 KB, paid only by a program that opens a console; term a few hundred bytes. A console costs a pty (about 3.6 KB in
the kernel), a term process (its code shared between terms, about 20 KB of data and stack) and the guest's buffers
(about 1 KB). Under memory protection nothing new: the guest and term talk only through the pty.

### 19.8 Order of work and the cut line

1. The kernel op, its claim, ptytest's check. 2. term's `-m` and `-t`. 3. zcon.library: open, write, read cooked, the
glue in the runtime; then raw, `SetMode`, `WaitForChar`, the breaks, the options. 4. The desktop's CLI start. 5. gcon
and part k. 6. The Aminet program. 7. Docs, the review, the full tests. The cut line: items 1-5 are the feature;
the Aminet program is dropped first if the time runs out.

### 19.9 As built (2026-12-08, branch d57-steph, FS-UAE)

As planned in 19.2-19.5, with these differences and details:
- **The kernel op** is as 19.2 (commit of its own, first: it touches the shared `kernel/kernel.h` and `user/usys.h`);
  ptytest's `mode` and `mode-refused` check it (33 checks).
- **The pty's size** is set by the guest (`TTYC_SWINSZ`) before term starts: a program asking the bounds at once
  read the pty's default 24 x 80 before term's own size (gcon did, in the first run).
- **zcon.library** is 6,776 bytes (more than the plan's 3-4 KB: the key and output translations both ways, the
  options, the waits). Its console structures (about 1.1 KB each) are allocated per window.
- **The desktop's CLI start**: zdesk runs an Amiga menu line as `export ZINE_CONSOLE=window; LINE` (a setenv in zdesk
  pulled in 900 bytes of libz); the guest's `gx_con_std` gives `Input()` and `Output()` one console
  `CON://///AUTO/CLOSE/WAIT` (an empty title: the program's name).
- **`*` and `CONSOLE:`** name the program's console window when its `Output()` is one (the desktop's start).
- **`SetMode` on a handle that is a pty's slave** (a guest run in a terminal window) uses `TTYC_MODE` on that
  descriptor; on a console it is `SYS_ttymode` on the guest's own terminal.
- **RAW: with CLOSE**: the close gadget gives the raw event `CSI 11;0;0;0;0;0;0;0|` (IECLASS_CLOSEWINDOW, AmigaDOS
  Manual), then the end of the file; CON: with CLOSE -1; without CLOSE 0.
- **A full input** (512 bytes the program has not read): a further key in raw mode, or a Return in cooked mode, rings
  the bell and is not taken (the cooked line stays for a later Return); the pty is still read, so Ctrl-C works.
- **The Aminet program** (19.6): none found in the time. Looked at: jbpsnake (game/misc, a BBS door: "Copyright ...
  All Rights Reserved", shareware, no permission given: not fetched), TheGallows (game/think: a GUI game, shareware).
  A later candidate: any SAS/C CLI program started with `zine -w` (SAS/C's startup opens `con:10/10/320/80/` for its
  stdio; the string is in jbpsnake's binary).

### 19.10 The review of the code (2026-12-08), and what was done

One independent review of the diff (given the code, not this note). Its findings:

| Finding | Done |
|---|---|
| 1: a typed line was dropped without a word when the input had no room for it | the bell, the line kept for a later Return |
| 2: with the input full the pty was no longer read, so Ctrl-C was lost | always read; a raw key without room rings the bell |
| 3: ended terms could stay zombies (8 slots, reaped only in the idle wait) | reaped at every console write too; a full table reaps first, then says so once |
| 4: the read and `WaitForChar` loops pump the desktop's events, which can run program code that closes the console: a freed console used | each wait holds a reference; a console only it holds ends the wait |
| 5: the slave's name from the master's `st_ino` unchecked (a stack buffer of 16) | the number range-checked, else -EIO |
| 6: `gx_con_std` leaked a handle when the second failed, and the terminal's two handles when replaced | both freed |
| 7: RAW: with CLOSE gave end of file, not the close gadget's raw event | the event given first (19.9) |
| 8: a new ESC or `0x9B` inside an unfinished CSI was printed as text and lost | the old bytes printed, the new sequence started |
| 9: a control key inside a key's escape sequence (Ctrl-C after Alt+[) was swallowed; a cut `ESC [` at the end of a read kept | the sequence dropped and the key handled; a cut sequence dropped (a lone Esc is the key) |
| 10: `WaitForChar` did not see a character `UnGetC` put back | DOSTRUE then |
| 11: `SetMode` on a terminal handle set the controlling tty, whichever the handle was | `TTYC_MODE` on the handle's pty slave first |
| 12: term -m's descriptors 1 and 2 might be free, so an error could go into the display connection | not so: spawn's -1 is "the same descriptor", the guest's own 1 and 2 (19.3) |
| 13: the overlay loader reads `fh_Args` as a descriptor without the console check | left: overlay handles are files the loader opened itself |

Lesser points kept as limits (19.4): a Tab's echo is taken back as one column by Backspace; a console `Read`
pauses the program's other tasks (as a terminal `Read` did); `ZINE_CONSOLE` reaches what the program starts.

### 19.11 Sizes, memory and tests (2026-12-08, FS-UAE)

- **Sizes** (main `b7da75b` against this branch): kernel.bin 245,228 -> 245,296 (+68: `TTYC_MODE`); `/lib/zine/guest`
  164,676 -> 166,536 (+1,860: the console routing in Open/Read/Write/Close/Seek/ExamineFH/IsInteractive,
  `WaitForChar` and `SetMode` for every handle, the loader, the desktop's start, the idle wait's poll); term 39,024 ->
  39,332 (+308: `-m`, `-t`); zdesk 53,412 -> 53,532 (+120); zcon.library new, 6,776 bytes, loaded only by a program
  that opens a console. A program that opens none pays the runtime's glue only.
- **Memory** (stock A1200 with 4 MB fast, the desktop running, part k): chip 1,770 KB and fast 3,212 KB free; with
  gcon and its console window (the guest, zcon.library, a term) chip 1,770 KB and fast 2,800 KB.
- **Tests**: 19.12.

### 19.12 Tests (2026-12-08, FS-UAE, `tools/check.sh` fast mode, the guest parts at stock speed)

zine-guest-test all ten parts, 260 checks, none skipped (part k: 13 checks with the console windows' pixels);
zine-test, zine-emu-test, dpy-test, zdesk-test, mmu-test, pty-test (33 checks, `TTYC_MODE`'s two), zup-host-test and
zpkg-test passed. True-size pictures of part k in `~/.cache/zd57h/shots/` (the partner's PC). Not yet on the A1200.

## 20. Step (f) (2026-12-08): custom screens

The plan for step (f) of section 9, built on branch `d57-stepi` from main `136f322`. Where it differs from 4.5 and
4.7 it wins. *Proposed* until 20.10 says what was built (20.10-20.12: as built, the review, the tests). Stop line: about 25 hours.

### 20.1 What the partner sees

An Amiga program that opens a screen of its own (`OpenScreen`, `OpenScreenTagList`: a paint program, a fractal
viewer, a game's options screen) gets **a real screen of its own in front of the desktop**: its mode (lores or hires,
interlaced, its depth up to 8 planes on AGA, 6 lores or 4 hires on OCS/ECS, HAM, Extra Half-Brite), its palette (its
`SA_Colors`/`SA_Colors32`, and every `SetRGB4`/`LoadRGB4`/`SetRGB32`/`LoadRGB32` at once, in place), the screen's
title bar with its depth gadget, the mouse pointer, and its windows on it as AmigaOS draws them: overlapping, with
their frames, dragged by their title bars, sized, sent to the front and back, activated by a click, menus from the
right button in the screen's bar. **Left Amiga+N** (or the bar's depth gadget, or the program's `ScreenToBack`) puts
the desktop in front and the program keeps running; Left Amiga+N again brings its screen back. Programs that never
open a screen run exactly as before (20.8: the screen code is a library loaded at the first screen call).

### 20.2 The choice: a D55 screen, not a desktop window (4.5 kept; 4.7 as the fallback)

- **A D55 screen** (`DPY_SCREEN`, docs/d55-screens.md) is what a custom screen is: displayd shows planes in the
  client's own chip RAM with its own mode and palette, colours change in place (`SS_PALETTE`), Left Amiga+N is
  already there, keys and the mouse come with `win` 0. The screen's BitMap **is** those planes: a program that draws
  into `Screen->RastPort` or straight into the planes draws on the glass, as on AmigaOS, at no copy cost.
- **A desktop window** would cost a copy and a colour map for every change and could show only the desktop's 8 or 16
  colours with its fixed pens (`DPY_CANVAS`'s pixels are desktop pens, depth 1-4): a 32-colour screen loses colours
  and every `SetRGB4` repaints the whole picture. So it is only the **fallback** (20.6): when displayd refuses a
  screen (the desktop on a graphics card, D55 section 9: -ENODEV; a mode the chips lack; four screens open) or
  `ZINE_SCREEN=window` asks for it (4.7's per-program setting, for the tests and for a partner who wants the program
  beside the desktop).
- **D55's limits, taken as they are:** `w` 320 or 640 (another width: the BitMap is as wide as asked, at least 320
  or 640, and the left 320/640 pixels are shown; super-hires (`SUPER_KEY`) goes to the fallback); `h` up to the
  display's lines (a taller BitMap shows its top, `RasInfo->RyOffset` scrolls it: `MakeScreen`/`ScrollVPort`/
  `RethinkDisplay` send `SS_PLANES`); one screen a client (20.4: a guest's second custom screen in front means the
  first is closed with displayd and the second opened: each keeps its planes); no screen dragging (`MoveScreen`,
  `ScreenPosition` do nothing).

### 20.3 The one interface change: `DPYSF_POINTER` 64 (claimed first, its own commit)

D55 screens show no pointer (sprite 0 points at an empty line: right for `show` and the intro, wrong for a program
that wants clicks). **`struct dpyscr`'s flag `DPYSF_POINTER` 64**: sprite 0 is the desktop's pointer (the image
displayd already keeps for the kernel, `spr`; the kernel already moves it every frame); its colours are 17-19 as on
AmigaOS: a screen of 32 colours or more sets them itself (the guest writes Intuition's default pointer colours there
first), a smaller screen leaves the fixed part's (the desktop's pointer colours). An older displayd refuses the bit
(-EINVAL, `flags & ~63`): the guest opens again without it and says once that the screen has no pointer. Cost:
displayd a few instructions, the kernel nothing. Frozen in docs/frozen-interfaces.md (D57 step (f)), claimed in
docs/claims.md. No kernel, `usys.h` or `kernel.h` change; displayd's other checks are unchanged.

### 20.4 The runtime: windows on a screen, composited (`user/zine/libs/zscreen.c`, private, loaded on demand)

- **A screen** is the library's record: the `struct Screen` (346 bytes; its `ViewPort` with a `ColorMap` of type V39,
  `RasInfo`, `RastPort`, `BitMap`, `Font` topaz 8, `BarHeight` 10, the `WBor*`), its `DrawInfo` (version 3, its 13 pens),
  its palette (256 x 24 bits), its window stack, its title bar's own small canvas, its pub-screen name and state. The
  planes: one **chip RAM region of its own** (`gx_chip_region`: displayd's `CON_HOLD` needs a region's base), plane
  after plane, `BytesPerRow` rounded up to 8 bytes (AGA's 64-bit fetch), cleared to pen 0. `SA_BitMap`/
  `CUSTOMBITMAP` (the program's own planes, anywhere) goes to the fallback, whose BitMap may live anywhere.
- **Windows on it keep their own canvases** (as on the desktop: every window is smart refresh, 12.5), at the screen's
  depth, with the screen's pens (`struct gw` gets `depth`, `pens`, `dri`, `scr`: on the desktop they are the public
  screen's, unchanged). The runtime's window code is the same for both; the requests it sends to displayd for a
  desktop window (`DPY_WIN_NEW`, `DPY_WIN_SET` `WS_SIZE/FRAME/FLAGS/PLACE/STACK/TITLE`, `DPY_CANVAS`, `DPY_MENU`,
  `DPY_WIN_CLOSE`) go **to the library instead** for a window on a custom screen (one router, `gx_wreq`), and the
  library answers with the same events (`EV_KEY`, `EV_BUTTON`, `EV_MOTION`, `EV_FOCUS`, `EV_RESIZE`, `EV_MOVED`,
  `EV_MENU`) through the runtime's own event code: so gadgets, GadTools, menus' picks, IDCMP and the frame work on a
  custom screen without a second copy. The library is a small window server for its screens.
- **Compositing**: a window's changed rectangle is copied from its canvas into the screen's planes, clipped by the
  windows in front of it (rectangles subtracted: at most 16 windows a screen), a word-shifted copy plane by plane
  (asm-free C, 32-bit reads; the copy of a whole 320 x 256 x 5 window is 51 KB). Opening, closing, moving, sizing and
  restacking repaint the uncovered area: the windows under it from their canvases, and the screen's background (what
  no layer covers) **filled with pen 0**, as AmigaOS's backfill does (the program's own drawing in `Screen->RastPort`
  under a window is lost when the window moves away, as there). Order from the back: backdrop windows
  (`WFLG_BACKDROP`), the title bar (behind the backdrop windows after `ShowTitle(FALSE)`), the other windows.
- **The title bar** (not for `SA_Quiet`): `BARBLOCKPEN`, the active window's screen title (`WA_ScreenTitle`,
  `SetWindowTitles`' second argument) or the screen's, in `BARDETAILPEN`, `BARTRIMPEN` under it, the depth gadget at
  the right (a click: the screen to the back).
- **Input** (the screen's events, `win` 0, the screen's pixels): the window under the pointer is hit-tested; a left
  press activates it (`EV_FOCUS` to the old and the new: `ACTIVEWINDOW`, the frame redrawn) and goes to it in its own
  coordinates; releases and motion go to the active window (AmigaOS's rule), keys too; `Screen->MouseX/Y` and each
  window's follow. The frame's gadgets come back from the runtime as `WS_FRAME`: the library drags (an outline in
  complement drawn on the screen, the window moved at the release: `EV_MOVED`, `IDCMP_CHANGEWINDOW`), sizes (the
  same, then `EV_RESIZE`) and restacks (the depth gadget). `EV_FOCUS` 0 for the screen (Left Amiga+N, another screen
  in front) is `INACTIVEWINDOW` for its active window, and 1 gives it back.
- **Menus on the screen's bar** (the right button, unless the active window has `WFLG_RMBTRAP`): the runtime's own
  menu text (13.2's `DPY_MENU` bytes: disabled, check marks, separators, shortcuts, sub-items) is drawn by the library
  in the bar and below it, the pixels under it saved and put back; moving with the button held highlights, a release
  on an item sends `EV_MENU` with the same numbers zdesk's bar sends (sub-items + 1 in the high byte), a release
  elsewhere the null pick (`MENUPICK_NULL`), the verify first (`MENUPICK_VERIFY`). So `gmenu.c` is unchanged.
- **Several screens**: up to 4 a guest; the guest's front one is the D55 screen; `ScreenToFront` of another closes
  that one with displayd and opens the other (each keeps its planes and contents), `ScreenToFront`/`WBenchToFront` of
  the Workbench (the desktop) is `SS_FRONT` 0.

### 20.5 The calls

- **intuition** (in the library, copied into intuition's slots at the first call, as BOOPSI's are, 16.4):
  `OpenScreen`, `OpenScreenTagList` (`SA_Left/Top` ignored, `SA_Width/Height` (`STDSCREENWIDTH/HEIGHT`: the mode's),
  `SA_Depth`, `SA_DisplayID` (PAL/NTSC/default monitor, lores/hires/lace, HAM, EHB; super-hires: the fallback),
  `SA_Title`, `SA_Pens` (else the old look's pens, `DRIF_NEWLOOK` off, as the autodoc says; `SA_LikeWorkbench`: the
  Workbench's mode, depth and pens), `SA_Colors`, `SA_Colors32`, `SA_FullPalette`, `SA_Type`, `SA_ShowTitle`, `SA_Quiet`,
  `SA_Behind`, `SA_PubName` (private until `PubScreenStatus`), `SA_SysFont`/`SA_Font` (topaz 8 drawn; another font's
  TextAttr kept in `Screen->Font` only when it is in memory), `SA_ErrorCode` (`OSERR_NOMEM`, `OSERR_NOCHIPMEM`,
  `OSERR_UNKNOWNMODE`, `OSERR_PUBNOTUNIQUE`), `SA_DetailPen/BlockPen`, the rest ignored), `CloseScreen` (FALSE while
  windows are open, as V36+), `ShowTitle`, `PubScreenStatus`, `MakeScreen`, `RethinkDisplay`, `RemakeDisplay`,
  `QueryOverscan`, `MoveScreen`, `ScreenPosition`.
- **graphics** (the same library): `GetVPModeID`, `ModeNotAvailable`, `FindDisplayInfo`, `NextDisplayInfo`,
  `GetDisplayInfoData` (`DTAG_DISP`, `DTAG_DIMS`, `DTAG_NAME`), `BestModeIDA`, `ScrollVPort`, for the modes 20.2 shows.
- **In the runtime, both kinds of screen**: `ScreenToFront`, `ScreenToBack`, `ScreenDepth`, `WBenchToFront`,
  `WBenchToBack`, `LockPubScreen(name)` (a public custom screen of the guest's, by its name), `UnlockPubScreen`,
  `LockPubScreenList` (with them), `NextPubScreen`, `GetDefaultPubScreen`, `SetDefaultPubScreen`, `GetScreenData`
  (a custom screen's own), `GetScreenDrawInfo`/`FreeScreenDrawInfo`, `OpenWindow(TagList)` on a custom screen
  (`NewWindow.Type` `CUSTOMSCREEN` + `Screen`, `WA_CustomScreen`, `WA_PubScreen`, `WA_PubScreenName`, `WA_Backdrop`,
  `WA_ScreenTitle`), `SetRGB4`, `LoadRGB4`, `SetRGB32`, `LoadRGB32`, `SetRGB4CM`, `SetRGB32CM`, `GetRGB4`, `GetRGB32`,
  `ObtainBestPenA`, `FindColor`, `ObtainPen` (on a custom screen a pen's colour may be set: the screen is the
  program's), `ReleasePen`, `RPTAG_MaxPen`: on a custom screen's ViewPort or ColorMap they act on its palette (the D55
  screen's colours at once; the fallback's picture mapped again), on the Workbench's as before. `EasyRequest` with a
  window on a custom screen opens on that screen.

### 20.6 The fallback: the screen in a desktop window

A `WK_GUEST` desktop window of the screen's size (cut to the desktop's), titled with the screen's title. The screen's
BitMap (any memory) is composited as above; its changed rectangle is turned into the desktop's pens through a table
(each screen colour's nearest desktop colour, made again at each palette change) band by band into a 16 KB buffer and
sent with `DPY_CANVAS` (no second whole picture). The window's events come back as the screen's (its pixels are the
screen's), so everything of 20.4 works the same; Left Amiga+N is the desktop's own minimise. A drawing call on the
screen's own RastPort marks the screen changed (`gx_drew` knows its BitMap).

### 20.7 Memory protection and safety

Nothing changes: the planes are the guest's chip RAM, held by the kernel while shown (D55 6: a guest that dies
cannot free them under the display; displayd takes the screen off first). The guest never touches a chip register;
the pointer is displayd's. Every size from the program is range-checked (width and height 1-4096 for the BitMap,
depth 1-8, the palette's indexes, `LoadRGB32`'s counts, a pens array at most 32 long, a pub name 139 bytes).

### 20.8 Memory and size (*proposed*, measured at the build)

- `zscreen.library` about 10-14 KB, loaded only at a program's first screen call; the runtime grows by the router
  and the per-window pens (about 1.5 KB, every guest).
- A screen: its planes (320 x 256 x 5: 51 KB of chip RAM; 640 x 256 x 4: 80 KB), its record (about 2 KB), displayd's
  lists (D55 10: about 25 KB of chip RAM for a 32-colour screen); each window's canvas at the screen's depth.

### 20.9 Tests

- **Our `gscreen`** (C, `tools/tests/zine/gscreen.c`): an 8-colour hires screen (`SA_Colors32`, `SA_Pens`,
  `SA_PubName` made public, `LockPubScreen` by name, `GetScreenData`, `GetScreenDrawInfo`, `GetVPModeID`) with two
  overlapping windows (one with a menu); then a 32-colour lores screen (`SA_DisplayID` lores, `LoadRGB4`, `SetRGB32`,
  `LoadRGB32`), its own drawing on `Screen->RastPort`, `ScreenToFront`/`ScreenToBack` between the two screens and the
  desktop, `CloseScreen` refused while a window is open. It prints each step; the test clicks, drags and types.
- **`tools/zine-guest-test.sh` part `s`** (the stock A1200 with 4 MB fast, the desktop running): gscreen's lines; true
  size pictures checked by pixels: the screen's palette, the title bar, the windows overlapping and after a drag, the
  depth gadget, the menu open on the bar, the palette after `SetRGB32`, Left Amiga+N (the desktop back, then the
  screen), the pointer; IDCMP from a click, a key, the menu; `CHANGEWINDOW` after the drag; the fallback with
  `ZINE_SCREEN=window`: the screen in a desktop window, a click inside; memory with a screen open. **Mandel**
  (`gfx/fract/mandel.lha`, Aminet, Erik Trulsson 1997: "This program is hereby placed into the public domain.",
  fetched at test time with its SHA-256 pinned, never committed): its 320 x 256 x 5 screen, its palette (`SetRGB4`),
  the picture drawing, `q` ends it. Part `m` (68040, protection on) runs gscreen too.
- gmiss calls a function guest mode will never have (graphics' `LoadView`) instead of `OpenScreen`.
- Unchanged and run at the end: zine-test, zine-emu-test, dpy-test, dpy-mmu-test (show's screens: `DPYSF_POINTER`
  off), zdesk-test, mmu-test, zup-host-test, zpkg-test, zine-guest-test's other parts.

*Plan written 2026-12-08 from the code of main `136f322` (read) and the autodocs and the NDK 3.2's names and numbers;
nothing measured yet.*

### 20.10 As built (2026-12-08, branch d57-stepi, FS-UAE)

Built as 20.2-20.9 say, with these details read from the code:
- **Files**: `user/zine/libs/zscreen.c` and `zscreen.S` (the library, 27,028 bytes, loaded at the first screen or
  display-database call: its slots start as `jsr gx_zscreen`, as BOOPSI's), `user/zine/zscreen.h` (the private
  interface, `ZS_ABI` 1: the runtime's half `struct zs_rt`, the library's `struct zs_ops`), the runtime's router
  `gx_wreq` and the screen calls in `gintui.c`, the loader in `guest.c`, `gx_chip_region` in `gexec.c`; displayd's
  `DPYSF_POINTER` (20.3, its own commit).
- **The records are allocated at run time** (a screen's record about 2 KB, the menus' state about 3.8 KB at the first
  menu): as zero-filled data in the one-section hunk they made the library's file 37 KB.
- **A window's first request activates it** (WFLG_ACTIVATE, or the first window of a screen): the runtime knows the
  window's id only after `DPY_WIN_NEW` returns, so a focus event sent from inside it would find no window.
- **The fallback window** keeps a whole canvas in the desktop's pens (displayd's `DPY_CANVAS` wants `pstride` at least
  `bpr` x the window's height: a 16 KB band buffer was refused), placed at 16,16; the screen's colours are mapped to
  the desktop's nearest at each palette change.
- **A screen opened in front of another of the guest's** closes the old one with displayd (one a client) and opens it
  again when displayd refuses the new one.
- **Mandel** (Aminet, public domain) asks a 320 x 256 lores screen of depth 4 (its source says 5; the binary is
  older), a borderless backdrop window, and draws by `WritePixel`; it runs unchanged and ends with `q`.
- **Not done (left)**: double buffering (`AllocScreenBuffer`, `ChangeScreenBuffer`), a program's Copper list
  (`UCopList`, `VideoControl`), screen dragging (`MoveScreen`), `SA_Font` drawn (the bar and titles stay topaz 8),
  a `SetPointer` image, ASL's requesters on a custom screen (they open on the desktop), `ObtainPen(-1)` giving a free
  pen (the nearest colour is shared), gadget pens on a custom screen's own RastPort (no window: the public pens), a
  fallback window redrawing only what a drawing call without a rectangle touched (it converts the whole screen).

### 20.11 The review of the code (2026-12-08), and what was done

One independent review of the diff (given the code). Its findings:

| Finding | Done |
|---|---|
| 1: the menus' text freed while the menus were on the screen (a program changing them after MENUVERIFY) | DPY_MENU closes an open menu first; the text read after the verify |
| 2: the menus' dots and boxes not clipped to the screen | clipped; a box wider or taller than the screen cut, titles past the edge not shown |
| 3: a program's own BitMap smaller than the screen accepted | refused |
| 4: GetRGB32 with no table wrote over a local | the size asked without a table |
| 5: GetRGB4 past a custom screen's colours gave garbage | -1 |
| 6: the Mandel status check could not fail | its own log's line before its marker |
| 7: compositing after a resize that failed for memory read past the canvas | clipped to the canvas |
| 8: a drag or menu on one screen held another screen's drawing | held per screen |
| 9: a refused new screen left the old one dark | the old one opened again; its active window told |
| 10: NewWindow `Type` PUBLICSCREEN went to the Workbench; `WA_PubScreen(NULL)` ignored the default | both as the autodocs |
| 11: a Workbench program's display-database call loads the library, its stop line said "opens a screen" | the line names a screen or display function; the load stays (its calls are in the library) |
| 12: CloseScreen ignored LockPubScreen's visitors | counted; refused while held |
| 13: the fallback converts the whole screen after a drawing call without a rectangle | left (20.10) |
| 14: ObtainPen ignored `PENF_NO_SETCOLOR` | honoured; `-1` documented |
| 15: DrawInfo's resolution swapped | fixed |
| 16: a long SetDefaultPubScreen name dropped silently | said |
| 17: gadget pens on a screen's own RastPort | left (20.10) |
| 18: a refused `SS_PLANES` would show the region's header | the screen closed, the fallback used |

### 20.12 Sizes, memory and tests (2026-12-08, FS-UAE)

- **Sizes** (main `136f322` against this branch): `/lib/zine/guest` 166,536 -> 172,260 bytes (+5,724, every guest:
  the router, the per-window pens and depth, the public custom screens, the custom palettes' calls, the loader);
  `zscreen.library` new, 27,028 bytes, loaded only by a program that calls a screen or display function; displayd
  101,928 -> 101,944 (+16: `DPYSF_POINTER`); kernel.bin and zine unchanged.
- **Memory** (stock A1200 with 4 MB fast, the desktop running, part s): chip 1,770 KB and fast 3,212 KB free before;
  with gscreen's screen A (640 x 256 x 3: its planes 61 KB of chip RAM, displayd's lists) and its two windows chip
  1,707 KB and fast 2,737 KB free, the guest 391 KB (`ps`; its runtime, the library, its arenas and the chip region).
- **Tests** (`tools/check.sh` fast mode, the guest parts at stock speed where they say so): zine-guest-test all eleven
  parts, 289 checks, none skipped (part s: gscreen's two screens and their pixels, the fallback window, Mandel from
  Aminet; part m: gscreen under protection); zine-test (its NDK table part SKIPPED as before without
  `ZENIX_NDK_FD`), zine-emu-test, dpy-test, dpy-mmu-test, zdesk-test, mmu-test, zup-host-test and zpkg-test passed.
  True-size pictures of part s in `~/.cache/zd57i/shots/` (the partner's PC). Not yet on the A1200.

## 21. Step (f), part 2 (2026-12-08): what step (f) left

The plan for the left-overs of 20.10, built on branch `d57-stepj` from main `c863bb4`. Where it differs from 20 it
wins. *Proposed* until 21.9 says what was built. Stop line: about 20 hours, in this order.

### 21.1 Double buffering (`AllocScreenBuffer`, `ChangeScreenBuffer`, `ChangeVPBitMap`) and the frame's pace

- **The calls** (in zscreen.library, loaded on demand as 20.4's): intuition's `AllocScreenBuffer` (-768),
  `FreeScreenBuffer` (-774), `ChangeScreenBuffer` (-780); graphics' `AllocDBufInfo` (-966), `FreeDBufInfo` (-972),
  `ChangeVPBitMap` (-942). A `ScreenBuffer` is the NDK's 8 bytes (`sb_BitMap`, `sb_DBufInfo`) and ours after it; a
  `DBufInfo` the NDK's 84 bytes (its `dbi_SafeMessage` at 8 and `dbi_DispMessage` at 40 are the program's).
- **Where the buffers live:** a D55 screen shows planes inside one chip RAM region held by the kernel (`SS_PLANES` is an
  offset in it), so every buffer of a shown screen is a **slot** of the screen's region. `SB_SCREEN_BITMAP` wraps the
  screen's own BitMap (its slot 0: nothing allocated). The first buffer that needs planes of its own makes the region
  grow: a new region of as many slots as buffers (at most 4), the shown picture and every buffer's planes copied into
  their slots, the BitMaps' plane pointers moved, the screen opened again with displayd on the new region (behind,
  `SS_PLANES`, to the front: the desktop is not shown between), the old region freed. So a program that never
  double-buffers pays nothing, and one that does pays one picture of chip RAM a buffer, as on AmigaOS.
  `SB_COPY_BITMAP` copies the shown picture (the bar, the windows) into the new buffer. A program's own BitMap
  (`CUSTOMBITMAP` screens, 20.6's fallback) is shown from where it is.
- **`ChangeScreenBuffer`** (FALSE during a drag or with a menu open, as the autodoc says): the screen's RastPort's and
  RasInfo's BitMap become the buffer's (the embedded `Screen->BitMap` keeps the planes the screen opened with, as
  AmigaOS's), the windows and the bar are composited into it from then on, `SS_PLANES` shows its slot from the frame
  displayd answers (N); the fallback window shows it at its next flush. Both messages of the buffer's DBufInfo are
  replied (to their ports, if the program set them) once the vertical-blank count reaches N: then the old buffer is
  no longer fetched (safe) and the new one has begun to show (disp). `ChangeVPBitMap` does the same for the screen's
  ViewPort.
- **The frame's pace:** `WaitTOF` and `WaitBOVP` wait for the next vertical blank by the kernel's count
  (`CON_VBLANK`, D55 6), no longer `Delay(1)` (two of the runtime's 100 Hz ticks, never in step with the picture).
  The task waits as `Delay`'s do (another task of the program runs meanwhile); the runtime's idle wait, when the next
  thing due is a vertical blank (a waiting task, a buffer's messages), blocks in `CON_VBLANK` for that count instead
  of its 10 ms ticks. Without a display (-ENODEV) both fall back to `Delay(1)`.
- **What a program sees of displayd's answer:** N is count + 1, or count + 2 when the flip comes within the first 16
  lines of a frame (D55 4: the count may lag the beam there). A program that waits for its safe message, draws for
  more than about a millisecond and flips gets every frame; one that flips within a millisecond of the blank gets
  every other one. `WaitTOF(); ChangeScreenBuffer(); draw into the old buffer` (correct on AmigaOS, where a change
  made in the vertical blank shows in the same frame) may tear one frame here, since displayd's jump word is read
  before the guest runs: written in the notes; the messages are the safe way, as the autodoc says.
- **Test**: `gdbuf` (ours, C): a 320 x 256 x 4 lores screen, two buffers (`SB_SCREEN_BITMAP`, `SB_COPY_BITMAP`), 500
  frames of a box moving two pixels a frame between two bands whose pen is the frame's number mod 14, drawn top band
  first and bottom band last; it waits for the safe and disp messages as the autodoc's fragment does and prints the
  frames and the ticks they took. Part s: four pictures during the run, each with both bands the same pen and the box
  where that pen puts it (a torn picture shows two frames); at least 48 frames a second; then the same with
  `WaitTOF` + `ChangeScreenBuffer` without messages (the pace).

### 21.2 ASL requesters and EasyRequest on the screen they belong to

ASL's three requesters open on the caller's window's screen (`ASLxx_Window`), `ASLxx_Screen`, `ASLxx_PubScreenName`
(41, new: `LockPubScreen` by name, unlocked after) or the default public screen (`SetDefaultPubScreen` may name a
custom one), in that order, as the autodoc says. The screen mode requester lists the display database (20.5's modes:
`NextDisplayInfo`, `GetDisplayInfoData`'s names) instead of the desktop's one line, and answers the mode chosen with
its size and the most colours it has (`ASLSM_InitialDisplayID` selects one; its other gadgets and what it answers since: 25.5). `EasyRequest` and `AutoRequest` with no
window open on the default public screen likewise (with a window: its screen, as 20.5).

### 21.3 `SetPointer`, `ClearPointer`, `SetWindowPointerA`: the pointer's picture (one interface change)

The pointer is displayd's sprite 0; the kernel writes its two control words every frame (D38), so a program's picture
is copied into that sprite by displayd while it is the one to show. **Interface** (claimed in claims.md, frozen,
its own commit): `struct dpyptr` (first size `DPYPTR_FIRST` 76: size, hot spot x and y in the picture 0..15, the
colours 17-19, the picture: 16 rows of two words in sprite 0's layout, as `struct dpymouse`'s); `DPY_SCR_SET`'s what
`SS_POINTER` 6 (a[1] a `struct dpyptr *` or 0: the screen's pointer while it is in front, the colours its 17-19; 0
the desktop's again; -EINVAL for a screen without `DPYSF_POINTER`) and `DPY_WIN_SET`'s what `WS_POINTER` 7 (a[2] a
`struct dpyptr *` or 0: a `WK_GUEST` window's pointer while it has the focus and the desktop is in front, its colours
the desktop's pointer colours, the struct's ignored). Older displayds refuse both (-EINVAL): the guest says nothing and
the pointer stays the desktop's. On a graphics card (D43) `WS_POINTER` shows on the card's pointer.
The guest: `SetPointer` (data: two control words, h rows of two words, two end words; taller than 16 rows cut,
offsets -15..0 as the hot spot), `ClearPointer`, `SetWindowPointerA` (`WA_Pointer` 0 the default, `WA_BusyPointer`
a busy picture of our own drawing) and `WA_BusyPointer` at `OpenWindowTagList`. On a custom screen the library shows
the active window's pointer (`SS_POINTER`, the screen's colours 17-19), on the desktop the runtime sends `WS_POINTER`.

### 21.4 `MoveScreen` and dragging a screen down: documented, not built

A D55 screen fills the display; showing the desktop above a screen dragged down means the desktop's mode, palette and
planes for the top lines and the screen's below: a change of every display register in mid picture (BPLCON0-4, FMODE,
DDF, the modulos, up to 256 colours: about 10 lines of the Copper's moves on AGA), the desktop's own flips and drags
kept in the same list, and D69's checked Copper (a base part only in the vertical blank, 40 moves a line there) taught
a second base part. D55 left "several screens shown at once" out (its section 15) for that reason; it is a displayd
design of its own, with its reviews, not a left-over. `MoveScreen` and `ScreenPosition` stay no-ops; the title bar
drag does nothing (written in 21.9 and the man page).

### 21.5 Fonts, pens, sizes, several screens

- **`SA_Font`** (and `SA_SysFont` 1, the screen font): the font opened with `OpenFont` (a font in memory: topaz, or
  one the program loaded with diskfont.library), else topaz 8. The bar is drawn in it and is its height + 2
  (`BarHeight`), the screen's RastPort and DrawInfo carry it, and windows on the screen get a title bar of the screen's
  `WBorTop` + its height + 1 with their titles in it (the runtime reads the screen's RastPort font). The menus on the
  bar stay topaz 8 (written).
- **`ObtainPen(cm, -1, ...)`** on a custom screen allocates a free pen (not 0-3 and 17-19, not one obtained already,
  from the top down, as AmigaOS gives the highest free one) and sets its colour; `PEN_EXCLUSIVE` honoured,
  `ReleasePen` frees it, `ObtainBestPenA` shares an exact colour first, else takes a free pen.
- **Widths other than 320 and 640:** a narrower screen is shown centred (its BitMap's planes start inside a 320/640
  pixel line, the left margin pen 0, on a 16-pixel step); a wider one shows its left part and scrolls with
  `RasInfo->RxOffset` (`ScrollVPort`, `MakeScreen`): in whole fetch units (64 pixels on AGA, 16 on OCS/ECS) by the
  planes' offset, the rest by `CO_SCROLL` in a one-instruction Copper list with `DPYSF_SCROLL` (D55's own scroll).
- **Several guest screens in turn:** `ScreenToFront` between two screens and back (each keeps its planes), tested by
  pixels in part s; Left Amiga+N and the depth gadget as before.

### 21.6 20.11's two open points

13 (the fallback converts the whole screen after a drawing call without a rectangle) and 17 (gadget pens on a
screen's own RastPort): done if cheap, else left as they are.

### 21.7 A real program

If a free Aminet program that opens its own screen and double-buffers, with a clear licence to redistribute, is
found, it is fetched at test time (SHA-256 pinned, never committed) and run in part s.

### 21.8 Memory, size, safety

zscreen.library grows (about 4-6 KB); the runtime by `WaitTOF`'s wait and the pointer (about 1 KB); displayd by the
pointer (`SS_POINTER`, `WS_POINTER`: about 0.5 KB code, 76 bytes a screen and a guest window that sets one). A
screen's chip RAM grows only with its buffers. Every size from the program is checked (a pointer's rows, its offsets;
the buffers' count; a `ScreenBuffer` and `DBufInfo` are ours, found in our list before they are used). displayd
copies the picture out of the client's memory once (`dpy_peer`), into its own sprite; nothing of D69's protection
changes (the sprite is displayd's, the planes the guest's, held).

*Plan written 2026-12-08 from main `c863bb4`'s code (read) and the NDK 3.2's autodocs (intuition.doc AllocScreenBuffer,
ChangeScreenBuffer; graphics.doc AllocDBufInfo, WaitTOF, WaitBOVP; asl.doc) and include files' names and numbers.*

### 21.9 As built (2026-12-08, branch d57-stepj, FS-UAE)

Built as 21.1-21.8 say, with these details read from the code and the runs:
- **Files**: zscreen.library (`user/zine/libs/zscreen.c`, `.S`: the buffers, the slots, the messages, the pointer of
  the active window, the font, the pens, the margins and the scroll; `ZS_ABI` 2 with `vnext`, `vdue`, `pen`,
  `penfree`), the runtime (`gexec.c`: `gx_vsleeper` and the idle wait's `CON_VBLANK`; `gintui.c`: `WaitTOF`,
  `SetPointer`, `ClearPointer`, `SetWindowPointerA`, `WA_BusyPointer`, `ObtainPen`, `ObtainBestPenA`, `ReleasePen`,
  the window title's font; `greq.c`: a requester without a window on the default public screen), `asl.c`
  (`ASLxx_PubScreenName`, the display database's list, `ASLSM_InitialDisplayID`/`Depth`), displayd (21.3's
  `SS_POINTER`, `WS_POINTER`: `ptr_update` picks the picture, `mouse_image` copies it into sprite 0, the kernel's hot
  spot through `CON_MOUSE`), the tests `gdbuf` and `gsmore`, `tools/zine-guest-test.sh` part `j`.
- **The buffers' slots**: a buffer with planes of its own makes the screen's chip region grow by a slot (at most 4
  slots); the screen is opened again with displayd on the new region, so the desktop shows for a frame or two while
  that happens (the plan's "not shown between" was wrong: displayd has one screen a client and a screen's region
  cannot change in place). Programs allocate their buffers before they animate, so it is the moment the screen
  opens. Slot 0 stays the screen's own BitMap; the embedded `Screen->BitMap`'s planes move with the region.
- **`ChangeScreenBuffer` and the safe message**: the count displayd answers for the flip (N) is when both messages
  are replied. The runtime's idle wait blocks in `CON_VBLANK` for the earliest count something waits for; a program
  polling with `GetMsg` gets them at its next look (the pump asks the count when a message is due).
- **The pace on the stock A1200** (FS-UAE's A1200 with 4 MB fast: its fast RAM is on the 16-bit bus, so the CPU runs
  about as from chip RAM): a guest library call costs about 115 us and the guest's CPU drawing fills about 0.8 bytes a
  microsecond (a 320 x 32 x 4 band, 5 KB: 6.6 ms, chip or fast the same), so gdbuf draws two 320 x 8 bands and a 24 x
  24 box a frame (9.2 ms). With that it keeps 50 frames a second (750 frames in 753 ticks of the E-clock's 50 a
  second with the messages, 769 with `WaitTOF`, 751 with no drawing). A process started meanwhile (the test's own
  polling loop, `sleep` and `grep` once a second) took 4 frames a second from it on this machine: the test runs gdbuf
  in the shell's foreground and takes its pictures by the host's clock.
- **Tearing**: four pictures taken during the run each show one whole frame (both bands in the pen the box's place
  gives). A flip asked within the first 16 lines of a frame is answered two frames on (D55 4's rule for a lagging
  count), so a program that draws less than a millisecond a frame gets 25 frames a second; one that draws more gets
  50 (written in 21.1).
- **`RectFill`**: the middle of each row written by longs, not bytes (bdraw.c, shared with take-over: +192 bytes of
  its blob).
- **The pointer**: on a custom screen the active window's own picture (`SS_POINTER`) in the screen's colours 17-19;
  sent again when the screen is opened again (a grown region, `ScreenToFront` of another) and when 17-19 change. On
  the desktop a guest window's picture shows while it has the focus (`WS_POINTER`), in the desktop's pointer colours.
- **ASL**: `ASLxx_PubScreenName` and the default public screen as 21.2. The screen mode requester lists the modes of
  the display database (PAL or NTSC as the machine: lores, interlaced, hires, HAM, EHB; hires HAM on AGA), the
  requester's screen's mode selected first; the answer is the mode's nominal size and, for the screen's own mode, the
  screen's depth (else the most the mode has).
- **`SA_Font`**: a font `OpenFont` finds (diskfont's, once the program opened it; topaz 8 otherwise); the bar is its
  height + 2, the screen's RastPort, TextAttr and DrawInfo carry it, windows on the screen get `WBorTop` + its height +
  1 and their titles in it. The menus on the bar and the depth gadget's drawing stay topaz-sized.
- **`ObtainPen`** on a custom screen: `-1` takes the highest free pen (4 and up, not 17-19), an exclusive pen or one
  already exclusive is refused, `ReleasePen` frees; `ObtainBestPenA` shares an exact colour, else takes a free pen.
- **Widths**: narrower than 320/640: the BitMap's planes start inside the shown line on a 16-pixel step (a 256-pixel
  screen at 32), the margins pen 0, the mouse's x moved back by the margin. Wider: `DPYSF_SCROLL`, a fetch unit (8
  bytes AGA, 2 OCS/ECS) of margin on the left, `RxOffset` as the planes' offset in whole units plus BPLCON1's delay
  (AGA's 35 ns steps across PFxH0-7, OCS/ECS lores pixels) in a one-instruction Copper list; the mouse's x moved on by
  `RxOffset`, its y by `RyOffset`. A change of `RxOffset` is two flips (the list, then the offset): for a frame the
  new delay may show with the old offset, a jitter of up to one fetch unit (written; one list with `CO_PLANE` would
  be one flip, not needed so far). OCS/ECS hires scrolls by two pixels (BPLCON1 counts lores pixels).
- **Found and fixed on the way (fix when found)**: displayd's short screen (lower than the display) pointed its
  empty line's plane at the pointer's sprite since `DPYSF_POINTER` (step (f)): stripes below a 200-line screen (its
  own commit); `MoveScreen` remains a no-op (21.4).
- **Not done (left)**: 20.11's points 13 (the fallback converts the whole screen after a drawing call without a
  rectangle) and 17 (gadget pens on a screen's own RastPort): neither is cheap (every drawing call would have to report
  its rectangle; the gadget code takes its pens from a window); a pointerclass object's picture (`WA_Pointer`: the
  default is shown); sprites wider than 16 or taller than 16 rows (cut); the menus in `SA_Font`; a real Aminet program
  that double-buffers (21.7: none found that fits: dev/src/doublbuf.lha, the cleanest user of the calls, has no
  licence; gfx/show/DBufDTAnim has none plainly and needs an animation file; gfx/show/CyberAnim may be distributed
  with conditions but is an ANIM player needing a file and cybergraphics; the details in the Knowledge note).

### 21.10 The review of the code (2026-12-08), and what was done

One independent review of the diff (given the code, not this note's conclusions). Its findings:

| Finding | Done |
|---|---|
| 1 (must): AGA BPLCON1's PF1H6-7 written at bits 12-13 (PF2H0-1) and PF2H6-7 lost: a lores scroll of 16 pixels or more wrong | the AGA manual's table: PF1H6-7 bits 10-11, PF2 four bits up; the Knowledge note corrected |
| 2 (must): a centred or scrolled screen's rows drawn to BytesPerRow end xoff bytes past the last plane (past the region) | each slot (and the first region) a margin longer; a buffer's clear and copy cover the slot |
| 3 (must): a program's own BitMap copied into its slot ran xoff bytes into the next row, its rows unchecked | the copy as wide as the row after the margin; a BitMap shallower or lower than the screen refused |
| 4 (must): the "no desktop" failure freed the planes at the BitMap's origin, not the region's | the region's start and size |
| 5 (must): a pointer replaced in place (same struct) kept the kernel's old hot spot | the hot spot the kernel has kept and compared |
| 6 (should): a WaitTOF or a buffer's messages waiting when the display goes: the idle loop spun | everything woken and replied when the count says -ENODEV |
| 7 (should): WaitTOF woken by another SIGF_SINGLE left its vertical-blank wake behind | cancelled after the wait |
| 8 (should): an `SB_SCREEN_BITMAP` buffer of a buffer's slot did not keep the slot from being given out again | a count a slot |
| 9 (should): ObtainBestPenA returned an exclusive pen; ReleasePen by one of two holders freed a shared pen | a count a pen (255 exclusive); an exclusive exact colour takes a free pen |
| 10 (should): RxOffset's two flips | written (21.9) |
| 11 (note): grow()'s region fields uninitialised when the arena is not found | set to 0 |
| 12 (note): FreeScreenBuffer with a message replied but not collected | left: the autodoc makes it the program's |
| 13 (note): OCS/ECS hires odd RxOffset: the mouse a pixel off | RxOffset made even there |
| 14 (note): `WS_POINTER`'s comment in proto.h lacked -ENOMEM | added |
| 15 (note): the same pointer copied again at every focus change | left (a client may replace its struct in place) |
| 16 (note): a scratch copy of the test script in tools/ | deleted |

### 21.11 Sizes, memory and tests (2026-12-08, FS-UAE)

- **Sizes** (main `c863bb4` against this branch, files as on the disk): `/lib/zine/guest` 172,260 -> 174,880 bytes
  (+2,620, every guest: WaitTOF's wait, the pointer calls, the pens, the window title's font); `zscreen.library`
  27,028 -> 32,768 (+5,740, loaded only at a screen call: the buffers, the pointer, the font, the pens, the margins
  and the scroll); `asl.library` 14,020 -> 14,868 (+848, loaded on demand); displayd 104,608 -> 105,732 (+1,124:
  `SS_POINTER`, `WS_POINTER`); take-over's blob 146,688 -> 146,880 (+192: `RectFill`'s long writes). Kernel, zine and
  usys.h unchanged.
- **Memory**: a program that does not double-buffer pays nothing new; each buffer with planes of its own is one
  picture of chip RAM more in the screen's region (gdbuf's 320 x 256 x 4: 40 KB, its two buffers 80 KB in all), a
  ScreenBuffer record 60 bytes and its DBufInfo 84 in fast RAM; a window's own pointer 76 bytes (in the guest, and a
  copy in displayd while it is set); a screen's record 256 bytes more (the pens' counts). gdbuf and gsmore end with at
  most 5 of the guest's 15 regions held (`zine: regions`), chip 1,770 KB and fast 3,207 KB free before them on the
  stock A1200 with 4 MB fast and the desktop running.
- **Tests**: `tools/zine-guest-test.sh` part `j` (stock A1200 with 4 MB fast): gdbuf with the messages 750 frames
  in 753 ticks of 50 a second, with `WaitTOF` 769, no drawing 751, `WaitTOF` alone 751; four pictures during the run
  each one whole frame; gsmore's pointer on the screen (its block in colour 17, the arrow in 18 after ClearPointer)
  and on a desktop window, the ASL file requester by PubScreenName and the screen mode requester (PAL lores, 320 x
  256, depth 5) on screen C, EasyRequest on the default public screen, SA_Font's bar of 11 lines and BorderTop 12,
  ObtainPen's 31 30 -1 31, the 256-pixel screen centred, the 480-pixel screen scrolled by RxOffset 100, C and D in
  turn (20 checks, at stock speed and again in fast mode, its pictures taken at gdbuf's own markers). Part m: gdbuf
  under protection on the 68040. `tools/check.sh` (fast mode) with zine-guest-test (its eleven earlier parts, 290
  checks, none skipped; part j joined its split after), zine-test, zine-emu-test, dpy-test, dpy-mmu-test, zdesk-test,
  mmu-test, zup-host-test, zpkg-test and screen-test (the short screen's fix): all passed. True-size pictures in
  `~/.cache/zd57j/shots/` (the partner's PC). Not yet on the A1200.

## 22. Music players (2026-12-27): interrupts, CIA timers and the sound chip (HippoPlayer)

The partner 2026-12-27: "I want to test running a wb program in Zenith. Maybe HippoPlayer". A player is a Workbench
program that also does what 3.4 lists as breaking the model: it takes the audio channels from audio.device, puts its
play routine on a CIA timer's interrupt and writes Paula's registers. Facts about AmigaOS from the RKRM (Hardware,
Devices: audio.device), cia.resource's and exec's autodocs; HippoPlayer 2.67's own source was read for what it calls.

### 22.1 What the guest gets

- **The vertical blank** (`AddIntServer` on interrupt 5; other numbers are said once and never called), **`Cause`** (run
  at once), **`OpenResource`** for ciaa.resource and ciab.resource. `AddICRVector` gives CIA-A's timer B (any
  one of the four under memory protection: 23.33); the others are answered as taken, as on a busy Amiga: a player then tries the next.
  The resource's own IntVectors (64 bytes in) name who has a bit: StopWatch looks there, not at the call's answer.
- **audio.device**: an open with a channel map has all four channels: the runtime opens a frames stream at the sound
  server and gives it no frame, so sndd leaves Paula alone and every other Zenix program finds the sound busy; the
  program then writes Paula itself. A second opener gets ADIOERR_ALLOCFAILED. `CMD_WRITE` (the device playing by
  itself) is refused with IOERR_NOCMD: not built.
- **The chips.** Without memory protection they are open, as ever (D8). With it: the custom chips' page can be read
  (VPOSR, DMACONR), and written only while the program holds the channels (`GUEST_CHIPS`), only when root or a member
  of the group zine started it, never with `MMU=STRICT`: the blitter and the Copper reach all chip RAM, so this is the
  trust that `zine -t` already asks for (`OwnBlitter` ends it: 29.28). The CIAs' addresses and the clock's show a page of the guest's own: LED,
  mouse button and timer writes do no harm, and the runtime reads timer B's period from it.
- `OwnBlitter` waits for a running blit when there is no protection (the display server's own blits are not
  held off: 22.4), `BitMapScale` and `ScalerDiv`, `ClearEOL`, `VideoControl` (nothing), `InitRequester`, `Request`
  and `EndRequest`, GENERIC_KIND, and a Read that asks for more than the memory behind its buffer.

### 22.2 On time (the kernel's part)

The first version called the interrupts at the runtime's switch points, the second by SIGALRM at the 100 Hz tick. The
partner heard it: "the sound feels a bit more stuttery". Measured in the runtime: 3 ms off on average, and once a second 20 to
60 ms, always in the same system call: HippoPlayer changes its window's title every second, and a signal waited for the
display server's answer. On AmigaOS an interrupt runs whatever a task waits for. So:

- `GUEST_TIMER`: the real timer B, its interrupt as `SIGVTALRM`. Without protection the program sets the timer itself;
  with it the runtime tells the kernel the period it finds in the guest's page, after every interrupt.
  Without protection the first `OpenResource` of ciaa.resource says so to the kernel (`GUEST_TIMER` 2, 2026-12-30): since D135 the
  mouse's wheel is asked by the same timer, and that stopped the timer a program had set just before `AddICRVector`.
- The two signals run their handler inside a server call (docs/architecture.md, "ZINE's guest mode"). The handler may
  ask the kernel for the time and little else (-EBUSY): the message under way is in the program's memory, and a second
  one would lose it. A fault or an exit there waits for the answer, then ends the guest (139). An interrupt that never
  returns loses its level after one slice, and kill -9 ends it.
- The runtime's lists may be half changed when an interrupt comes, so Signal, PutMsg and ReplyMsg from one are kept and
  done at the runtime's next look (a ring of 32); `Disable` holds the interrupts off, `Enable` runs what
  came meanwhile.
- The handler has the highest level until it is done, also in a guest that slept or already ran. What still held it up
  on the stock A1200, found by timing each one in the kernel: a sleeping guest was woken at its ordinary level, behind
  the file server; the disk driver's loop, which copies by the CPU inside one system call (now a point before each sector and
  while the drive seeks, `guest_point`: only the guest's handler runs there); and the kernel's idle loop, which went to
  sleep on a process woken in the moment between its last look and the STOP, until the next tick (that one was
  every program's, not only a guest's).
- (2026-12-28) The server's level comes back down with the guest's. A request sent in the moment an interrupt was due took the
  interrupt's level to the server; the handler then ran and gave the level back, but the guest was not waiting just then, so the
  server kept it, and the next interrupt, only its equal, waited for the server's slice. `guest_calmed` (kernel/proc.c) after every handler that ran inside a call.
- (2026-12-28) A timer's interrupt comes also while the runtime shows what a program drew from inside the alarm's handler (`look`,
  23.19): the display server's 40 ms held the timer off, at an interrupt's level at that. `look` lets SIGVTALRM in, which gives
  the level back, and the timer's interrupts have a stack of their own (6 KB, for a program that takes a timer). Both together lost one or
  two beats in one of four rounds of `gplay busy` on the 68040 (found with a line from the kernel for each interrupt that found
  the one before still waiting).
- (2026-12-29) The next interrupt comes before the level is given back. One that came while a handler ran waits until it ends;
  the kernel then took the guest's level down first, and the disk or display server ran before the waiting one was handled:
  a beat or more lost in 3 of 30 rounds of `gplay busy` on a loaded emulator, none in 30 since. `guest_done` (kernel/signal.c) leaves the
  level as it is while another interrupt is due; a handler that ran a whole slice has lost it already, as before.
- (2026-12-29) `prot_full` (user/libz.c) asked its question once and kept the answer. In an interrupt inside a server call the
  kernel answers almost every call with `-EBUSY`, and that was kept as "no protection": a guest whose first question came there
  told the kernel nothing about the tempo its player had set, and got its interrupts at the timer's slowest. A guest asks
  at its start now, and a refusal is no longer kept.

Measured in FS-UAE (an emulator: how even it is, not how fast; E-clocks, 709 to the millisecond, a period of 14,188):

| Machine | before | now |
|---|---|---|
| 68040, protection, Zenith on a graphics card's picture, the CPU as fast as it goes | 3 ms off on average, 63 ms at worst | 14,074 to 14,267 in most rounds of 257; 12,213 to 16,117 in the worst |
| the same at a 68040's own pace | up to 0.5 s | 13,910 to 14,518; 8,432 to 19,942 in the worst |
| the stock A1200 with 4 MB fast, zdesk, gplay changing titles and reading files without a pause | up to 30,561 (23 ms late) | 14,017 to 14,361 |

The recorded sound against another player's rendering of the same module (loudness onsets, one-second windows): the
median match 0.47 before, 0.74 now, no drift over a minute. The partner on the second recording: "Sounds amazing".
**Not yet on a real Amiga.**

### 22.3 Tests

`tools/zine-guest-test.sh` parts p (the stock A1200 with 4 MB fast) and q (68040, protection): `gplay` counts timer B's interrupts
while it waits and while it changes titles and reads files without a pause (none lost, none half a period late), then the
vertical blank's, the channels, Paula's registers, the registers semaphores keep, ScalerDiv, the long read; then an
illegal instruction in the interrupt inside a server call, an interrupt that never returns, the chips after
CloseDevice (139 under protection), a user who may not have them, and gplay whole once more.

Part d installs HippoPlayer's two archives and ReqTools' as their user would (`zine install`; fetched from Aminet at
test time, never committed): the menu line, `S:HippoPlayer.group`, `reqtools.library`, and all of it gone after the
uninstalls.

### 22.4 Left

- HippoPlayer's scopes use the CPU when `AllocRaster`'s memory is not chip memory, so they meet the display server's
  blits only on a machine without fast RAM. Saving its preferences is not tried.
- A timer for a second guest at the same time. (audio.device's own playing: 23.27.)

A gadget let go of (2026-12-27): a boolean gadget the pointer has left, and one that only wants GADGETDOWN, tells the
program about the release as Intuition does, IDCMP_MOUSEBUTTONS with SELECTUP. reqtools' file list waits for it: without
it the list and the path field were deaf after the first click. Part b's `ggad` checks both.

The order gadgets are drawn in (2026-12-27), measured with a small program on Kickstart 3.1 (40.68): `OpenWindow`,
`RefreshGadgets`, `RefreshGList` and `RefreshWindowFrame` (which draws all of them, not the border's alone) draw the list's last
gadget first, so where two overlap the first is on top, as it is the first to get a click; `GT_RefreshWindow` draws GadTools' own
gadgets only. reqtools relies on it: its message requester's background is the list's last gadget, and drawn last it covered
the OK button. A text or number field's inside is not filled either: its text goes over what is there, and only
`GT_SetGadgetAttrs` clears the old text's place. Part b's `ggad` checks both.

A proportional gadget (the same day, the same machine): its inside begins 4,2 in from the frame's corner, 1,1 with the
2.0 look (`PROPNEWLOOK`), at the corner without a frame. Intuition keeps the knob's place in the gadget's Image, relative
to the inside; with a program's own picture for a knob the size is the picture's, and only the ways it can move are
written. HippoPlayer's volume slider has a left-over 36 there, which the runtime had added, so its knob stood on the
button beside it. `CWidth`, `CHeight`, the borders and `HPotRes`/`VPotRes` (65535 * body / (65535 - body), at most
65535: a click beside the knob moves the pot by that much) are filled in now.

### 22.5 Commands (2026-12-27): Execute, SystemTagList

`user/zine/gcmd.c`. HippoPlayer unpacks an archived song with `c:lha >nil: x -IqmMNQw "FILE"` in a folder of its own, takes
the folder away with `c:delete FOLDER ALL QUIET`, and starts a program chosen in a requester with `run NAME`. There
is no AmigaOS Shell here, so a command line is done by what Zenix has:

- An AmigaOS program (the name as given, then `C:NAME`) runs as a guest of its own, `zine -g`, a process beside the
  caller's: its arguments as typed, `<`, `>` and `>>`, the caller's current directory. The caller waits (its other
  processes and its interrupts go on: a player plays on) and gets the return code; `run` and `SYS_Asynch` do not wait.
  It is another process, so the two do not see each other's ports or memory.
- LhA's and LZX's `x` and `e` are `unlha` and `unlzx` (their own switches are left out; a last `FOLDER/` is `-d`). The
  prefix's own `C:lha`, when there is one, goes first.
- `Delete`: the runtime's own, with `ALL` through `rm -r`. A volume or an assign itself and patterns are refused.
- `Assign` changes the assign table (D29 16.8's parser), `Execute FILE` runs a file's lines (at most 8 KB; no `.KEY`, no `IF`).
- Another command of AmigaOS's (`zx_known`) is not run and says so: SystemTagList answers 20; Execute, which cannot tell
  a return code, DOSTRUE. A name that is nothing: DOSFALSE or -1, IoErr 205.

`FindCliProc` and `MaxCli` know the one Shell process, the program itself. `DisplayAlert` is a requester on the desktop
("Continue" and "Cancel"; "OK" for a dead end). `RunCommand` is not there. The runtime grew by 9 KB of code.

`tools/zine-guest-test.sh` part x: `gexe`'s checks of each of these, and an alert answered both ways from the keyboard.

### 22.6 A program's own tasks, and who has the keys (2026-12-27)

HippoPlayer's scopes are tasks it makes itself, with a stack of 3000 bytes. On AmigaOS that is enough: drawing, windows
and input are other tasks' work. Here the runtime's own code runs on the caller's stack, went below its end and wrote
over the program's memory. `AddTask` gives such a task a stack of the runtime's: the program's size and 8 KB, with the
guard every other task has; what the program had put on its stack is copied, and `tc_SPLower`/`tc_SPUpper` stay the
program's own.

A window opened without `WFLG_ACTIVATE` does not take the keys from another window of the same program (the window
flag `WF_NOFOCUS` 16, `EV_WM_NEW`'s `arg` bit 0x200): it comes up in front, not active, as Intuition does it. A
program's first window still gets the keys, as every new window on the desktop does.

A signal that is already there when `Wait` is called no longer lets the caller keep the CPU when an interrupt has made
a better task ready: that one runs first, as with exec. HippoPlayer's scope (priority -30) waits for a signal its
vertical-blank server sends; once a picture took longer than a frame, the signal was always there and the player's own
window never ran again. A program that polls (`GetMsg`, `SetSignal`) sees what its interrupts sent, too.

The CPU's blits (`BltBitMap`, `BltBitMapRastPort`, `ClipBlit`, `ScrollRaster`, `BltTemplate`) move 32 pixels at a time
at any offset (`user/zine/bblit.h`, compared with the bit by bit way by `tools/host/zine-test.sh`); they went bit by bit when source
and destination differed in their place in a byte, which a scope's picture in a window nearly always does.

`AllocRaster` and `FreeRaster` take words: HippoPlayer leaves dirt above them, and the free then asked for 4 GB (an
alert when a scope closed). A task's own `tc_MemEntry` list is kept by `AddTask` and freed with the task, the MemLists
themselves too.

A file of Zenix's given to `zine -g` by its whole path reaches the program with its volume (`/home/x/a.mod` as
`Zenix:home/x/a.mod`: AmigaDOS's `/` at the start is the folder above, so it was found only while the current folder was
the root's), and one with a space in quotes. Other arguments go as typed.

Zenith painted its own title and gadgets over a guest's window at every `SetWindowTitles` (the frame of pictures did
not ask whether the window has a frame of Zenith's; zdesk's did), and what the guest did not draw again stayed as rows
of dots. A guest's window gets nothing of either frame now; `zine-desk-test` looks at one that changes its title.

Part p's `gplay` checks the tasks, the keys and the rasters: `scope`, `keys`, `stack` and `raster`.

### 22.7 Workbench programs: the calls they stopped at (2026-12-27)

Thirteen well-known Workbench programs were tried; one worked, most stopped at a call guest mode lacked. About ninety
were added: `user/zine/gmore.S` (one line a call: library, offset, C function, registers; a table `bases()` puts into
the jump tables), `gmore.c` (exec, graphics, intuition) and `gdosm.c` (dos). What is behind them:

- **exec:** semaphores by name, `ObtainSemaphoreList`, `Procure`/`Vacate`, `InitStruct`, `MakeFunctions`, `FindResident`
  and `InitResident`, `AddDevice`, `AddResource`, `AddMemHandler` (kept, never called: memory is given back by nobody
  here), `SumKickData`; `ColdReboot` is refused with a line.
- **dos:** a file handle knows its Zenix path (`NameFromFH`, `DupLockFromFH`, `ParentOfFH`, `OpenFromLock`), `ExAll`,
  `SelectInput`/`SelectOutput`, `MakeLink`, `ReadLink`, `SetFileDate`, `SetFileSize`, `DateToStr`, `StrToDate`, `ReadItem`,
  `ErrorReport`, `NewLoadSeg` and `RunCommand` (the program in the caller's own process, as AmigaDOS does).
- **graphics, intuition:** pixel lines and arrays, `BltPattern`, `Flood`, `BltMaskBitMapRastPort`, `FontExtent`;
  `GetPrefs`, `ViewAddress`, `ViewPortAddress`, `LendMenus`, `TimedDisplayAlert`. (Hardware sprites: 23.23.)
- `LoadView`, `MakeVPort` and `MrgCop` work for a screen's own ViewPort since 23.27; a program that builds its own View wants the whole machine, and is told so.

- **Text:** a guest's `Text` puts whole bytes into each plane instead of a pixel at a time, and draws `SetSoftStyle`'s
  bold, italic and underlined, which were left out before.

The guest runtime grew from 200,280 to 222,424 bytes (22.8's settings and 22.10 among them).
`tools/tests/zine/gcalls.c` (parts a and m of `tools/zine-guest-test.sh`): 33 checks.

### 22.8 A program's own screen in a window, or over the whole display (2026-12-27)

The partner's decision (docs/decisions.md): both, a window by default, and an Amiga monitor's shape. On a deep screen
(Zenith on a graphics card: `DPYCAP_PIXELS32` and 15 bits or more) no screen of the chips' is asked for and its planes are
in fast RAM. `zscreen.library` keeps what is shown as a 32-bit picture: the changed part's planes are converted (four
pixels a plane at a time), with the program's own palette, HAM and Extra Half-Brite decoded, and drawn with `DPY_PIXELS`.

- **Shape:** a monitor of that time drew 640 x 256 as high as 640 x 512. So a hires line is drawn twice, a lores pixel
  twice both ways, interlaced hires as it is, super-hires half as wide. A window that would not fit the desktop is made
  smaller with its shape kept. Clicks and the pointer's place are turned back into the screen's pixels.
- **The window** is a `WK_GUEST` with the new flag `WF_FRAME` 32: the server's own frame, so it moves, hides and closes as
  every window does. Its close gadget is that of the active Amiga window on the screen, or of the front one that has one.
- **The whole display** is a `WK_OVERLAY` over it (an overlay may have a `WS_POINTER` too): black around the picture, which
  is as large as whole steps make it when that fills three quarters one way, else stretched to the edge, its shape
  kept. It is given back when another window gets the keys. Esc stays the program's.
- **Switching:** Right Amiga+Return while the program runs; the last way is remembered for it. `~/.config/zine/screens`
  (`user/zine/gscreen.c`) has the lines `default window|full`, `key <RA-Return>` (or `none`) and `PROGRAM window|full`;
  `ZINE_SCREEN` (`window`, `full`) goes before the file.
- **On the chips** (zdesk) a screen of the display's own stays the default; `window` gives the framed window in the desktop's
  colours, a pixel a pixel, and the key switches there too, as long as the program shows no buffer of its own.
- A screen on the program's own BitMap may have its planes anywhere.
- **Left:** a program that writes into its planes by hand (not through graphics.library) is not seen changing in a window;
  an 8-bit card shows the picture as on the chips, not doubled; HAM8 on a screen of the chips' own: 22.17.

`tools/zine-screen-test.sh`: `gscreen` in Zenith, looked at in the card's pixels (colours, sizes, clicks, the key, the file).

### 22.9 Text in a program's own window: console.device (2026-12-27)

A program that opens `console.device` on a window (editors, monitors, old tools) had its writes sent to the shell.
`/lib/zine/libs/console.device` (`user/zine/libs/console.c`, 7,600 bytes, loaded at the first such `OpenDevice`; unit -1
stays the runtime's small `RawKeyConvert` base) makes the window's inside a grid in its font:

- **Writing:** text, wrapping, the control characters, the ANSI and private sequences with a sequence split over two
  writes, colours and styles, tab stops, insert, delete and scroll; the ConUnit's fields (the cursor, the grid, the
  pens) are kept as programs read them.
- **Reading:** the keys the window's IDCMP did not ask for, as the USA keymap and the special keys' sequences give them,
  with the reports asked for (the place, the bounds, raw events, the new size, the close gadget). A read waits, and can
  be aborted.
- **Not there:** every unit is a `CONU_STANDARD` (no memory of the text, so lines are not wrapped anew by a resize);
  a program's own keymap (`CD_SETKEYMAP`), copy and paste.

`tools/tests/zine/gcdev.c` (part k): the text looked at in the window's pixels, the reports, an abort, typed keys.

### 22.10 input.device (2026-12-27)

`user/zine/ginput.c`: `IND_ADDHANDLER` and `IND_REMHANDLER` (CygnusEd and every hot key tool need them), `IND_WRITEEVENT`
and `PeekQualifier`. A handler gets (timer events since 23.20) the keys, buttons and pointer moves of the guest's own windows, in the order of the
handlers' priorities and before Intuition's part; it may change an event or keep it. **Limits:** it never sees what other
programs' windows get. `gcdev` has a handler that keeps one key, and writes another.

### 22.11 What programs look for in a machine (2026-12-27)

With memory protection on, some programs ended at their start because they look at the machine itself: SysInfo and
EaglePlayer read an A3000's and A4000's chips (0xDE0003, 0xDE0043) and Gayle's number (0xDE1000), VirusZ the Kickstart's
size at its end. A guest now has its own page (22's, for the CIAs and the clock) at 0xDE0000 and 0xDE1000 too, which
reads FF there (none of those chips), and the Kickstart ROM to read. A write to the ROM or the custom chips still ends
it. Without an MMU they reach the real machine, as before. `gcalls` reads all three (parts a and m).

SysInfo then waited for ever on the clock chip: **battclock.resource** is there now (`ReadBattClock`; setting the clock
does nothing), and **CIA-A's counter** (0xBFE801, the vertical blanks), by which it measures the machine, counts in the
guest's own page while the program has a vertical blank server or a timer interrupt. A program that polls the counter
with neither still sees it stand. **DosBase's RootNode** has a DosInfo whose list is the volumes and assigns (as
`LockDosList` gives them, renewed by it), for programs that walk it themselves. Before them is one device,
`Zenix` (SysInfo crashes on a machine without one); its exec device cannot be opened.

### 22.12 The Workbench's colours for old programs (2026-12-27)

Programs written before the DrawInfo, and many after, take pens 0 to 3 for the Workbench's grey, black, white and blue.
On the desktop pen 0 is the dark ground, so EaglePlayer's buttons were black, SnoopDos had a strip of another colour and
a console was dark on dark. Now a guest's desktop has its own order of pens: 0 to 3 are the desktop's colours nearest to
those four (each a different one), the desktop's others follow; the DrawInfo, `GetRGB4`/`GetRGB32`, `FindColor` and
`ObtainBestPen` all speak of that order. The guest draws, inverts and reads pixels in it, and `DPY_CANVAS` carries the
map (`struct dpycanvas`'s `map`): displayd turns each long of the planes into the desktop's pens as it copies them, with
a short way for the common case that no pen above 3 is in it. (The partner's decision of 2026-11-17, "colours 0-3
Workbench-like", for every look at once.) A guest with an older displayd shows its windows in the wrong
colours until the desktop is started again. displayd grew by 712 bytes.

GadTools, found with DeluxePaint V's demo: a list's label is above it by default, also when `ng_Flags` has only
`NG_HIGHLABEL`; a check box is 26 x 11 whatever the NewGadget says, unless `GTCB_Scaled`.

### 22.13 A window as big as its screen is the screen (2026-12-27)

On an Amiga a window has no picture of its own. Old programs with a screen open one window over all of it and then draw
through either RastPort, or into the planes: SysInfo's picture goes into the planes, its text through the screen's
RastPort and its buttons through the window's. Here every window had its own canvas, so each button wiped what was
around it. Now such a window, alone on its screen with nothing over it, has the screen's planes for its canvas
(`direct_on` in zscreen.c, `ZSR_DIRECT` and `canvas` in zscreen.h), and nothing is copied when it draws. Its own canvas
takes the picture back before a second window, a menu, a size or a screen buffer comes, and it is direct again after.

**Limits:** while a menu is there, what the program draws on the screen's own RastPort under its window is lost when the
window is painted again; so it is while a second window is there on a screen of the display's own (in a desktop window:
23.19). `gcalls` checks it ("one picture").

### 22.14 What a speed test does: chips written in passing, chip RAM read through (2026-12-27)

SysInfo's SPEED turns the sprites off while it measures and sets a colour; memory protection ended it at the first of
these writes. A guest's write to DMACON (`$DFF096`), the sprites' registers (`$DFF120-$DFF17F`) or the colours
(`$DFF180-$DFF1BE`) is now dropped (INTENA's and INTREQ's since 23.19) and the program goes on (`guest_access` in kernel/signal.c). None of them would be
right on a desktop that others share, and none is needed for the program's work. Every other chip register ends the
program as before, with the hint to `zine -t`: a program that sets a Copper list or interrupts needs the
machine (the blitter is done in software since 23.21). How the write is dropped is the CPU's: a 68030's fault frame has its DF bit cleared; a 68040's PC is already
behind the instruction and its other pending write-back is done; a 68060 and Emu68 would run the instruction again, so
ZINE's handler gets vector 2 and steps over it (`skip_write` in guest.c).

Then SysInfo times chip RAM: it reads the first 512 KB straight through. What is not the program's own holds the kernel
and other programs' pictures and stays closed; a read there now shows the guest's page 0 (nothing but its ExecBase),
read only, page by page as they are touched (`G_STUB`, bit 11 of the descriptor: a page the guest is given later takes
the place). Page 0 is chip RAM for it, so the time is chip RAM's. Other memory not its own: 23.47. A write to an A3000's chips (`$DE0000-$DE1FFF`) is dropped too: SysInfo takes a value that stays for a
Ramsey. `CacheControl`, and CACR and DTT1 read in
`Supervisor()`, answer with the caches the CPU has on.

SysInfo 4.4 in FS-UAE's 68040 (the same settings, a clean Workbench 3.1 against Zenith with protection on): 5,727
against 5,384 Dhrystones, 4.44 against 4.19 MFlops, chip RAM 83.06 against 78.72. An emulator's numbers: only their
ratio (94%) says anything. With protection off it is 5,403: protection costs about 0.2% here, the rest is what runs
beside the program (22.15).

**Limits:** the condition codes are those from before the instruction where it is stepped over; MOVEM and MOVES to
these registers end the program. Without memory protection the write reaches the chips, as before. `gcalls` checks it
("chip writes", "chip reads", "no A3000 chips"), `gpoke` that a Copper pointer still ends the program.

### 22.15 What runs beside a program (2026-12-27)

Measured with a program that reads the beam's place without a pause and notes every gap, the same one on both systems in
FS-UAE's 68040 (so only the proportions mean anything): a clean Workbench 3.1 (with Wasabi's daemon) takes 1.7% of the
time from it, Zenix's console 1.0% (the 100 Hz tick), the desktop's test session 2.8%. A program with a vertical
blank server lost 4% more: each frame's SIGALRM took 0.9 ms. Two things made it slow. `wake_sleepers` (proc.c) looked
at all 64 process slots whenever anything was due; it now stops when it has seen the `ntimer` sleepers and alarms
there are, which every sleep and time-out in the system gains from. And the runtime asked the kernel for the time
twice; a signal's handler now gets the tick in d1.

### 22.16 A window's frame, and letters past ASCII (2026-12-27)

A window's frame and title were drawn through the window's own RastPort, so a write mask, a pattern or a style the
program had set there applied to them too: CygnusEd sets a mask, and its title bar was empty. The frame now has a
RastPort of its own for each drawing, as Intuition's borders do not depend on the program's (`gcalls` "frame"). Topaz 8
has Latin-1's letters and signs (160-255, before a box each): Linux's font where it has them, an accent put on the
letter or a glyph drawn in tools/mkzfont.py where it has not (`gcalls` "topaz latin-1").

CygnusEd opens on the desktop when a window 656 wide fits there, and on a screen of its own only when it does not (its
own choice, read from the program): on a Workbench of 640 it is a screen.

Known and left: SysInfo's "kickstart" line shows an address and a version without a meaning. It takes the upper half of
exec's `lib_IdString` for the ROM's address. Zenix has no Kickstart, a program may not read the ROM, and a header of
ours at such an address would take a 64 KB block from every program.

### 22.17 HAM8 on a screen of the chips' own (2026-12-27)

AGA's HAM8 has the control bits in the chips' first two planes; an AmigaOS program's BitMap has them in its last two,
and graphics.library gives the chips the planes in that other order. ZINE did not, so a HAM8 picture came out in wrong
colours (in a window it was right: the picture is worked out by the CPU there). The display service does it for a
screen with `DPYSF_HAMTOP` (128), which zscreen.library sets for HAM with 8 planes. `gscreen ham` (part s) shows it.

### 22.18 What Belle's Paint, DesignWorks and Iconian asked for (2026-12-27)

- **A big block given back in parts.** A block over half an arena has a region of its own, and any `FreeMem` inside it
  gave the whole region back to Zenix. A cruncher that frees the end of what it still reads (Belle's Paint's) lost its
  program. Such a region now keeps its free chunks as every other and goes back when all of it is free ("freed in
  parts").
- **`ItemAddress`** with a sub-item's number for an item without sub-items gives the item, as measured on Kickstart 3.1
  ("itemaddress"); ZINE gave 0, and DesignWorks wrote through it.
- **rexxsyslib's `InitPort` and `FreePort`** (-228, -234; named in rexx/rxslib.i): a port in the program's own memory
  ("rexx port").
- **Layers of the program's own**: `NewLayerInfo`, `CreateUpfrontLayer`, `CreateBehindLayer`, `DeleteLayer`,
  `WhichLayer`, `DisposeLayerInfo`, `InitLayers`: a RastPort with a place and a clip on a BitMap ("own layer"). Not
  there: layers that cover each other (said once), super bitmaps, hooks, moving and sizing.

DesignWorks opens its screen and both its windows. Belle's Paint then writes the blitter's registers itself and
needs the whole machine (`zine -t`). Iconian ends at once because its classes are not installed, and ends the same
way on Workbench 3.1 ("chunkyimage.class v2 not available").

### 22.19 Borders and line patterns as measured (2026-12-27)

Measured on AmigaOS 3.1 with a small program that runs there and in ZINE; `gcalls` holds the numbers.

- **The size gadget's border** ("borders"): `WFLG_SIZEGADGET` alone, or with `WFLG_SIZEBRIGHT`, makes the right border
  18 wide; `WFLG_SIZEBBOTTOM` makes the bottom one 10 high; both make both. ZINE had only ever done one.
- **Gadgets in a border** make it wide enough for them when the window opens, never narrower: with
  `GACT_RIGHTBORDER` and `GFLG_RELRIGHT` 1 - LeftEdge (without: the window's width - LeftEdge), with
  `GACT_BOTTOMBORDER` the same from TopEdge, with `GACT_LEFTBORDER` LeftEdge + Width, with `GACT_TOPBORDER`
  TopEdge + Height. A borderless window gets such a border too. DesignWorks's page covered its bottom bar.
- **`Draw` and `PolyDraw` in the RastPort's `LinePtrn`** ("line pattern"): one bit per pixel along the longer side
  from bit `linpatcnt`, from bit 15 after `FRST_DOT`; a 0 bit is the BgPen in JAM2 and nothing in JAM1, `INVERSVID`
  turns the pattern round; the count goes on from line to line until a `Move` starts it afresh. Drawn once per clip rectangle, the
  count moves once. `DrawBorder` follows the
  pattern too and leaves the pen's place and the count as they were. Not measured, so left solid: ellipses.
- **A gadget class's RastPort** (`gpr_RPort` and `ObtainGIRPort`; gboopsi's "gadget rastport"): the pens 1 and 0,
  JAM1, no area pattern, whatever the window's own holds; ZINE gave a copy of the window's (JAM2), and DesignWorks's
  disabled tools were a grey pattern without their pictures.
- **`DrawImage`** leaves the RastPort's pens and mode as they were ("drawimage"), and draws 32 pixels at a time
  through the CPU's blit instead of pixel by pixel.
- **An AppIcon** opens under the windows, as an icon on Workbench does; it lay on top of DesignWorks's screen. It is a
  backdrop window (`WA_Backdrop`, until now ignored on the desktop), and a new window flag `WF_BACK` 64 has the display
  server put it there from its start (`EV_WM_NEW`'s `arg` bit 0x400 tells the desktop). Sent to the back afterwards, it
  sometimes came up in front all the same: the desktop's own raising came last. A backdrop window that asks to be
  active (`WA_Activate`) comes up in front as before.

## 23. A user's own Workbench (2026-12-27)

The partner: "Would it be possible to point Zine to a workbench installation? [...] then it could use the requested
libraries". 6.1 said a user may do that with their own copies; this is how. Their Workbench is on the PiStorm's NVMe,
which Zenix has no driver for, so the files are copied to a folder on Zenix's own disk (by AmigaOS, over the network):
nothing on the AmigaOS drive is mounted or written. A mounted PFS3 or FFS volume (both read-only by default) does as well.

- **`PREFIX/Workbench`**, a link `zine workbench FOLDER` makes (`user/zine/prefix.c`; the folder must hold a `Libs`, in
  any case). At the guest's start (`gdos.c` `workbench`) its folders become the last ones of their assigns: `Libs` and
  `Classes` of `LIBS:`, `Fonts` of `FONTS:`, `Locale` of `LOCALE:`, `C` of `C:`, `Devs` of `DEVS:`. So the order is
  `/lib/zine/libs`, the prefix's `SYS`, OpenMUI, the Workbench: it only fills gaps. An assign held four folders then
  (three before; 12 since 23.18); the prefix's `assigns` file is read after it, and a line there replaces the whole assign as ever.
- **Read only** (`gx_wpath`, `gx_in_wb`): open for writing, delete, rename, protect, date, link and a command's output
  there answer 223 (write protected), also for root and on a writable copy. A new file goes to the assign's first folder,
  the prefix's own. The path is judged by its text: the same folder reached as `Zenix:home/...` is an ordinary one.
- **Not taken** (`guest.c` `wb_not`): libraries that drive hardware or need exec's or the ROM's insides. A program that
  finds such a library may choose a way that cannot work here, where without it it takes the plain one.
- **Not used**: `Prefs/Env-Archive` (another machine's settings), `L:`, `S:`, devices in `DEVS:`. Programs that take the
  whole machine (`zine -t`) see their own folder only, as before.

*Verified* in FS-UAE by `tools/zine-wb-test.sh`, with a "Workbench" made of ZINE's own test library.

### 23.1 What AmigaOS 3.2's own libraries needed

Each of the 181 libraries, classes and gadgets of the partner's OS 3.2 drawers was opened in FS-UAE, a guest for each
(`tools/tests/zine/gopen.c`). At first about half answered; what was missing:

- **The version from the RomTag.** `InitResident` (`bres.c`, take-over's too) gives an auto-init library's base the type,
  name, version and id string of its RomTag where its InitStruct table gives none, before its init code runs. The OS's
  classes have only a revision in their table: their version was 0, older than every program asks for.
- **A newer one than ours** (`guest.c` `lib_file`): asked for a version above our own file's, `OpenLibrary` goes on to
  `LIBS:`, so the Workbench's datatypes or rexxsyslib answers; ours stays the one for every program that does not ask.
  The built-in ones (exec, dos, intuition, graphics...) have no other: refused as before. `ZINE_GDEBUG` says each refusal.
- **utility.library is 47** (`gname.c`, `gstub.S`): the named objects (V39) and `VSNPrintf`, `Strncpy`, `Strncat`,
  `SDivMod64`, `UDivMod64` (V47). The divides go by shifts: the 68060 has no 64-bit divide instruction.
- **icon.library is 47**: the calls of V44 and later (`GetIconTagList`, `DupDiskObjectA`, `DrawIconStateA`,
  `IconControlA`...) and the memory lists. It reads and draws the planar image; a palette-mapped one (OS 3.5's, NewIcons)
  is still passed over, `IconControlA` says that there is none. **workbench.library and locale.library are 47**: they had
  every call, `WhichWorkbenchObjectA` (no Workbench window) apart.
- **96 libraries at once** (32 before): one ReAction window opens about 25 small ones.

*Verified* (FS-UAE, 2026-12-27): with these, ReAction's `window.class`, `requester.class`, `layout.gadget`, `listbrowser`,
`texteditor` and the others open, `arexx.class` and `rexxsupport.library` too. `lowlevel.library`: 23.53. **Not yet**: what drives hardware or a graphics card. The datatype classes and `amigaguide.library` open since 23.2.

### 23.2 What AmigaOS 3.2's own programs needed

Clock, Calculator, TextEdit, IconEdit, Find, and the Time and WBPattern preferences of the partner's Workbench were started on
Zenith. What they asked for:

- **Version 47 in the ROM's libraries** (`g47.c` `gx_v47`): with a Workbench folder linked, the built-in libraries that say 40
  say 47. Without one they say 40 as before: a program that finds 47 expects the OS 3.2 files to be there too. Behind it
  are the public calls of V45 to V47: exec `NewMinList`; intuition `ShowWindow`, `HideWindow` (the desktop has no hidden
  windows for programs: hidden is behind all the others), `IntuitionControlA` (no public tag: 0); gadtools
  `SetDesignFontA`, `ScaleGadgetRectA` and `NG_GRIDLAYOUT` (a VisualInfo holds the cell and the grid's corner); layers'
  hidden layers as answers. asl.library and iffparse.library are 47 always: their files have no later call.
- **The Workbench's `datatypes.library` goes before ours** (`guest.c` `whole`): its classes are made from
  `datatypesclass`, which ours does not have. With it the picture, sound, text and AmigaGuide datatypes open.
- **Backfill hooks** (`g47.c`): `InstallLayerHook`, `DoHookClipRects`, `CreateUpfrontHookLayer`,
  `CreateBehindHookLayer`, `WA_BackFill`; `EraseRect` clears by the layer's hook. The hook is called once for each
  rectangle of the clip region, in the canvas's coordinates.
- **`GM_LAYOUT`** goes to every BOOPSI gadget with a relative flag, also when the window opens with its gadgets
  (`WA_Gadgets`), not only from `AddGList`. ReAction places its whole window by it.
- **The list of data types.** On AmigaOS the startup's `C:AddDataTypes` reads `DEVS:DataTypes` into a list that every program
  shares. A guest's memory is its own, so `guest.c` (`gx_dtlist`) runs that command inside the guest, at its first
  `ObtainDataTypeA` or `NewDTObjectA`: a program that only opens the library does not wait for it. Without the command in the
  folder it says so. A descriptor's code is a chunk of its file, loaded by dos `InternalLoadSeg` through the program's
  read function (called with the autodoc's registers and with dos `Read`'s; at most 8 MB; no overlays).
- **`DrawBevelBoxA`**'s `GTBB_Scale` (the design font's cells), `GTBB_FrameType` ridge, icon drop box and V47's context frame
  with its headline.

*Verified*: the calls by `tools/zine-wb-test.sh`; the programs by hand in FS-UAE (68040, 2026-12-27, screenshots): they
open, draw their gadgets and stay. **Never on the A1200.**

A RastPort whose write mask is 0 (never set up) takes `WritePixelLine8`, `WritePixelArray8` and `WriteChunkyPixels` in every
plane: `penmap.image` draws its pictures that way (IconEdit's tools).

### 23.3 The frame's gadgets

The partner (2026-12-27): "window border gadgets looks really bad". They were 9 pixels wide in an 11-line title bar. They are
now drawn from measurements of an AmigaOS 3.2 Workbench screenshot (`user/zine/bframe.h`): close 19 pixels wide, zoom and depth
23, size 18 x 10, each with AmigaOS's picture. An active window's whole border has the fill colour, as there, not the title
bar alone; an inactive one's gadgets lose their white. The window frame, the sysiclass images and a custom screen's bar use
the one drawing. The clicked areas (`fg_at`) are the gadgets drawn. GadTools' cycle arrow, radio button and check mark have
the shapes of the same screenshot.

### 23.4 Scroll bars and arrows

The partner (2026-12-27): "scroll bars and scroll buttons, the arrow buttons are not very nice, so please check Workbench
screenshots and compare." A test program with every kind of proportional gadget ran on AmigaOS 3.2.1; its pictures, pixel by
pixel, gave the rules, drawn in one place (`user/zine/bscroll.h`) for Intuition's proportional gadgets, GadTools and
propgclass:

- **PROPNEWLOOK**: the trough is dotted, every other pixel in the shadow pen, the next line's between them. Without a frame the
  knob is a raised box with edges one pixel wide; with one (a single dark line) the knob has only a dark line before and after
  it, the way it moves. The knob is light, held or not.
- **In a window's border** the trough's ground and the knob have the border's colour (the fill pen in an active window, else the
  background's); the knob is light while held. A gadget counts as in the border when it reaches into it, whatever its flags say.
- **Without PROPNEWLOOK**: an even trough, a solid dark knob (light while held), a dark frame two pixels wide at the sides. The
  inside starts 4,2 in; 1,1 with PROPNEWLOOK.
- **GadTools**: a raised box, the dotted trough 4,2 in, a raised knob with double sides, in the fill colour while held. A list
  view's arrows are 9 lines high.
- **The knob's length** is rounded up; propgclass takes it from one line less than PGA_Visible and PGA_Total.
- **The arrows** are open angles: 10 x 5 in a window's border, 8 x 5 in GadTools, 8 x 4 to the left and right.

The same comparison showed two more differences, also changed: GadTools' radio buttons are 17 x 9 whatever the program asks (but
with GTMX_Scaled), a line of text and GTMX_Spacing apart, their texts on the left without a flag, the gadget's own text ignored;
and a window with a size gadget has a zoom gadget without WA_Zoom too, its other box the smallest size (ZipWindow's).

### 23.5 ReAction's preferences: the DrawInfo of 3.2, a gadget's own picture

ReAction's preferences crashed on a write to address 16. It hangs a glyph on a GadTools button: `GadgetRender`'s `NextImage`,
where ours had no image. On AmigaOS 3.2.1 a button, a check box, a cycle, a palette and each radio button have one there (asked
of each kind by a test program). Ours now have a `struct Image` that draws nothing itself; what a program links to it is drawn
over the gadget. A chain of images goes on after a BOOPSI image, too. The `DrawInfo` is version 3 as there: 13 pens and
`dri_Screen`. `ZINE_GTRACE=intuition` also says BOOPSI's calls, with the class NewObjectA is asked for.

### 23.6 expansion.library

Small and built in, for the programs that ask which boards there are (AmigaOS 3.2's ShowConfig ends at once without the
library). `FindConfigDev` finds none: the boards belong to Zenix's kernel and a guest may not touch them. `MountList` is an
empty list; `GetCurrentBinding` and `AllocConfigDev` answer 0. The other calls are not there and are named when called.
ShowConfig then says the processor, the custom chips, the versions and the program's own memory, with no board under BOARDS.

### 23.7 The guest's own terminal as an Amiga console (AmigaOS 3.2's More)

More asks its console for its window with an `ACTION_DISK_INFO` packet and ended with "Console packet failed": there was no
port to send it to. `pr_ConsoleTask` and `fh_Type` of a handle on a terminal (or on one of 19's console windows) are now one
port, `gx_hport` (gdosm.c); a packet put on it by `PutMsg`, or sent by `DoPkt` or `SendPkt`, is answered at once, as in
take-over mode: `DISK_INFO` as AUX: does (type 'CON', `id_VolumeNode` 0: no window), `SCREEN_MODE`, `WAIT_CHAR`; others are
refused (said with `ZINE_GDEBUG`). A file's handle has no port there, as before.

A program that knows of no window asks the console itself. So once `SetMode` makes the guest's own terminal raw, that
terminal goes through zcon.library like a console window (19.4): keys as the Amiga's, the bounds report, Latin-1, the
cursor's on and off. While the terminal is cooked its input is the kernel's as before; its output stays with the library
(More turns the cursor on after `SetMode(0)`). It takes one of the library's 4 consoles. A form feed now clears a console,
these and 19's windows, as on the Amiga.

Compared with More on AmigaOS 3.2.1 (pages forward and back, a file of short lines and one of 80 and 81 characters): the same
pages, except going back over lines exactly as wide as the window, where More's own count is a few characters off, because a
full row wraps at once on the Amiga and at the next character on a terminal. Found on the way, in the terminal itself
(kernel/term.c, the text consoles' and Zenith's): a colour or a cursor report after a full row lost the wrap, so the next
character was drawn over the last column.

### 23.8 The iconify gadget (2026-12-28)

AmigaOS 3.2's own programs (Calculator is one) ask for a gadget that puts the window away: `WA_IconifyGadget`. Measured on
AmigaOS 3.2.1 with five windows: it is the leftmost of the gadgets on the right (left of zoom, of depth without a zoom gadget,
or alone at the edge), as wide as they are, `WFLG_HASICONIFY` (0x40000000) is set in the window's flags, and a click sends
`IDCMP_CLOSEWINDOW` with code 1, where the close gadget sends 0. Intuition does nothing more: the program closes its window
and puts an icon on the Workbench itself (17.5's AppIcons). Ours is the same, except that the gadget is not in the window's
gadget list; none of the frame's are. `gasl` clicks it.

### 23.9 The volume answers for itself (2026-12-28: AmigaOS 3.2's Find, WBPattern)

Find, with "All" ticked, searched nothing: it takes the volumes of dos's list, passes by one without a `dol_Task` (on AmigaOS a
disk not in its drive), and asks the rest by packets. `Zenix:` now has a task, the port `gx_vport`, answered at once like the
console's (23.7): `ACTION_IS_FILESYSTEM`, `DISK_INFO`, `LOCATE_OBJECT` (a lock 0 and an empty name: the root), `FREE_LOCK`; other
packets are refused with error 209. The volume's disk type is the one `Info` tells.

WBPattern's Use ended in "Error accessing file ENV:Sys/WBPattern.prefs": the prefix had no `ENV/Sys`. It is made with the
other folders (on AmigaOS the startup copies it from `ENVARC:`).

Menu shortcuts were compared, too: 3.2.1 takes the first item with the letter whatever its case or Shift, as ours did; when
that item is disabled it sends `MENUPICK` with `MENUNULL` and looks no further, where ours went on to the next. Now the same.

Tried in Zenith the same day, with a user's own copies of the programs: Calculator (and its icon on the desktop and back),
TextEdit (typing, Save As), IconEdit (drawing, Save As), MultiView (a text, a PNG), Find, WBPattern.

### 23.10 Opening things as the Workbench does (2026-12-28: Find's "View File" and "Open Drawer")

`OpenWorkbenchObjectA` (workbench.library 47.2) answered 0, so Find's buttons did nothing. It makes a command line of the name
and the files its tags give (`WBOPENA_ArgLock`, `WBOPENA_ArgName`), `WBRun "NAME" ["FILE"...]`, which gcmd.c does for
`SystemTagList` and `Execute` too:

- an AmigaOS program: `zine -w` with the files, a process of its own, never waited for;
- a drawer, or another file: the desktop opens it, with whatever it opens such a file with (`zenith-files -o`; on zdesk alone
  `files`, `less` in a terminal window, or `show`);
- a program that is not there leaves its files to the desktop: Find asks for the Workbench's MultiView, and a user without a
  Workbench sees the file all the same.

FALSE and `IoErr` when nothing was there. `CloseWorkbenchObjectA` and `WorkbenchControlA` still answer 0. `gexe` checks it.

Zenith's file manager showed the 3.2 programs' icons as black scraps: their planes hold a stub and the picture is at the
file's end, an IFF `FORM ICON`, a palette picture (`IMAG`, AmigaOS 3.5's) or true colour in a zlib stream (`ARGB`). It now reads
both (`display/zfiles/amicon.c`, 2 KB; the inflater is libzt's), checked on the PC by `tools/img-host-test.sh` with made
icons and damaged ones. An AppIcon did not yet: 23.11.

### 23.11 Icons keep and show their colour picture (2026-12-28)

icon.library 47.2 read an icon's planes and left the `FORM ICON` after them alone, so a program that wrote an icon back
(new tool types, a new position) **lost its colour picture**. The form is now kept beside the DiskObject, in a list of the
library's own (the DiskObject has no room for it), with a sum of the planes: `PutDiskObject`, `PutIconTagList` and
`DupDiskObjectA` write it again, unless the program changed the planes (what was drawn must not hide behind the old picture).
`FreeDiskObject` frees it.

`DrawIconStateA` draws the picture in the nearest of the screen's pens, and `GetIconRectangleA` answers its size; the readers are
the file manager's (`display/zfiles/amicon.c`) and miniz's inflater, +8.5 KB in a library that is only loaded when asked for.
An AppIcon (workbench.library 47.3) is drawn by them, and on Zenith's true-colour display the picture itself lies over its window:
two tags of the runtime's own (`libs/zlib.h`) carry it, `ICON_PICTURE` (icon.library's `IconControlA`: the picture,
premultiplied) and `WA_ZPICTURE` (`OpenWindowTagList`: an image at the display, drawn after each part of the canvas shown).
zdesk's display, or a card of 8 bits, refuses such an image: the pens stay. The box round an icon is still the
window's grey. `gasl` checks what is kept, copied, dropped and drawn (`colouricon`, `drawcolour`, `colourgone`).

### 23.12 Areas and ellipses as AmigaOS draws them (2026-12-28: AmigaOS 3.2's Clock)

Clock's second hand was a few dots and its face had corners. It draws a hand as an area of almost no width; `AreaEnd` filled only
what lies between the edges, and an ellipse was a polygon of 64 sides. What AmigaOS 3.2.1 sets was measured, 24 areas and 15
ellipses, and is now drawn pixel for pixel (`garea.c`): an edge crosses a row at the first pixel its line has there, its
lowest row left out; the edges' lines belong to the area; an ellipse is followed by its error at each step (A. Zingl's
integer algorithm). Each pixel is drawn once, so COMPLEMENT and an area pattern come out right. The memory is taken for each area
and given back (16 KB were kept before) and no longer limits its edges. `ggfx` compares 42 shapes with AmigaOS's own pictures
(`shapes`).

Tried the same day: Time (every gadget), ShowConfig, Clock.

### 23.13 Devices and resources on exec's lists (2026-12-28: AmigaOS 3.2's ShowConfig)

Programs look for a device or a resource by its name on `SysBase`'s DeviceList and ResourceList; ZINE's own were on neither, and
ShowConfig's pages were empty. Each is now put there when it is made: timer.device and console.device at the start, input.device,
audio.device, battclock.resource and the CIAs when first opened. A device from a file is added by `InitResident`, as exec
does, unless its name is there already (console.device's file). `gcalls` checks both lists.

### 23.14 A Workbench's programs in the Amiga menu (2026-12-28)

`zine workbench FOLDER` also writes a line `NAME = zine -w 'PREFIX/Workbench/DRAWER/NAME'` for each program with a tool icon in its
Utilities, Tools and Programs, with the install's own code (15.3), so they are started from Zenith's Amiga Programs and zdesk's Amiga
menu without typing. The lines are known by the link's path: pointing anew, or `none`, takes out exactly those. System and
Prefs are left out: their programs format disks and set up AmigaOS itself. It takes the install's lock, as it writes the same file.

### 23.15 Screen modes and the keymap as AmigaOS gives them (2026-12-28: AmigaOS 3.2's ScreenMode, Overscan, Palette, KeyShow)

Eighteen of a Workbench's Prefs and Tools were opened one after another. ScreenMode ended with a division by zero: it lists the
modes whose flags say "for the Workbench" and "draggable", ours said neither, and its list was empty. Palette's own screen
opened in low resolution. KeyShow drew every key as `^@`. What AmigaOS 3.2.1 answers on a PAL A1200 was measured with a small
program (the flags of 68 modes, twelve questions to `BestModeID`, the default keymap) and is given now:

- `GetDisplayInfoData`: the plain modes 0x1CEBE0, HAM 0x1CEAE8, extra half-brite 0x1CFAE0, + 0x10000 for these in high
  resolution, + 1 interlaced; without AGA the flags of AGA's sprites are left out (not measured on such a machine). A mode without a
  monitor is the machine's own, PAL or NTSC.
- `BestModeIDA`: 640 x 200 where no size is asked for; `BIDTAG_SourceID` and `BIDTAG_ViewPort` give the size and the kind (HAM, EHB)
  of that mode, `BIDTAG_MonitorID` the monitor; interlace can be asked for.
- `AskKeyMapDefault` gives a real struct KeyMap of the USA keymap `MapRawKey` uses (about 1.1 KB, made when first asked for);
  console.device's CD_ASKKEYMAP and CD_ASKDEFAULTKEYMAP copy it. Alt's characters and the dead keys are not in it. It is not the desktop's
  own layout: a program that wants the character of a key uses `MapRawKey`, which does give that.

- GfxBase says what the machine is: DisplayFlags (PAL or NTSC), the normal and the greatest rows and columns, ChipRevBits0, and one
  MonitorSpec (`pal.monitor` or `ntsc.monitor`) on MonitorList, which MonitorInfo's Mspc is too; all of it was zero before. ScreenMode
  divided by that MonitorSpec's rows, Overscan lists only a monitor whose MaxOScan is larger than its nominal size
  (DimensionInfo has AmigaOS's; `QueryOverscan` stays at the nominal size, the size shown here).
- A chain of IntuiTexts or Images is drawn to its end (it stopped after 64: KeyShow's last keys had no text).
- A layer's Scroll_X and Scroll_Y move what is drawn, set by `ScrollLayer` or by the program itself (Palette's sample).
- `GTLV_CallBack` draws a list view's rows, `GTLV_ItemHeight` and `GTLV_MakeVisible` are heeded (Palette's coloured squares).
- frameiclass and sysiclass leave the RastPort's pens, mode and pen position alone; a window without a place, on a custom screen,
  opens under its title bar, or as high as it fits.

ScreenMode, Overscan, Palette and KeyShow now look as on AmigaOS 3.2. `gcalls` (its last eleven checks) and `gcdev`
("keymap") check all this against the measured values.

Found on the way: `zine` ended by `kill` left its guest running, windows and all, as only Ctrl-C (sent to the whole group) reached it.
`zine` now passes SIGTERM and SIGHUP on as SIGTERM and ends with the guest's status, 143 (part k). `kill -9` cannot be passed on.

**Later: an AppIcon without its grey window.** A program's icon on the desktop is a small window here. Zenith could hide that window
and draw its picture and name with the code of its own iconified windows, giving a double-click to the program. That needs
the icon's picture and the double-click in the display protocol (frozen interfaces, `docs/claims.md`), so it waits.

### 23.16 Sliders' levels and the keymaps (2026-12-28: AmigaOS 3.2's Serial, Input and Printer)

- A GadTools slider's level goes through the program's `GTSL_DispFunc` and is written by exec's formatting (it was C's printf: Serial's
  "%lD" showed "?"). Its place as measured on AmigaOS 3.2.1, which is not quite what the autodoc says: the room starts at
  `GTSL_MaxPixelLen`, or else at the width of the first level shown, 8 pixels left of the slider (7 right of it, 12 above, 3 below);
  `GTSL_Justification` counts from there over `GTSL_MaxPixelLen`, or else `GTSL_MaxLevelLen` characters; without `GTSL_MaxLevelLen` there is
  no level. `GTNM_Format` is heeded for a number gadget.
- `%lD` and `%lU` group the digits (9,600), as exec's RawDoFmt does on AmigaOS once locale.library is there; always with a comma.
- `keymap.resource` lists "usa" and "usa1", the two in AmigaOS 3.2's ROM; both are the USA keymap here. Input asks for "usa1" and
  gave up without it. Choosing another keyboard there changes nothing in Zenix (the desktop's own keyboard setting does).
- `zine workbench` also makes `KEYMAPS:` and `PRINTERS:` from the folder's Devs/Keymaps and Devs/Printers, when they are there.

`gcalls` checks "slider level", "grouped numbers" and "keymap resource". DefaultIcons' list is empty until there is
an `ENV:DefIcons.prefs` (AmigaOS has one in Prefs/Env-Archive; a Workbench's settings are not taken over).

### 23.17 Ten programs from Aminet (2026-12-28)

Started with `zine -w` in Zenith (FS-UAE, a 68040 with a graphics card), a Workbench's files there (23), each beside AmigaOS 3.2 where it
looked wrong:

| Program | What happens |
|---|---|
| OctaMED Professional 4.00 | runs: its own screen in a desktop window |
| OctaMED Soundstudio 1.03c | runs: its screen and its four windows; says that there is no ARexx |
| ViewTEK 2.1, FreeCell 1.8, On The Ball 1.30 | run (their first windows seen, not all they do) |
| Klondike92 | runs; its table is empty until New Game is picked, on AmigaOS too |
| MegaBall AGA | gets to its title screen, then wants hardware sprites (`AllocSpriteDataA`): it needs the whole machine (`zine -t`) |
| ProTracker 3.15, ABank 1.1 (AMOS) | end by a fault, both write the chips themselves: `zine -t` (AMOS programs there: d29 16.25) |
| NComm 3.07 | stops: no serial.device in guest mode |

What it found:

- **A program started from the desktop hung at its first picture through the Workbench's datatypes.library.** `C:AddDataTypes` runs in the
  program's own process (23.2), which has no CLI then, so the command waited for a Workbench's message. It is lent the guest's CLI
  and output while it runs. (No test: it needs AmigaOS's own files; seen with MegaBall.)
- **The depth gadget of a screen in the old look** (`OpenScreen` without pens) was half invisible, drawn in one pen on itself; it is drawn as
  AmigaOS 3.2 does now, measured on a 640 x 200 screen: dark, with the back box and the front box in the light pen.
- AmigaOS 3.2's RexxMast ends by a fault: it reads the insides of rexxsyslib.library's base, and ZINE's own has none. ARexx between
  programs would need one ARexx for all guests: not designed.

### 23.18 Eleven more programs from Aminet: file managers, editors, painters (2026-12-28)

As in 23.17: started from Zenith, a picture after some 50 seconds, what looked wrong compared with AmigaOS 3.2.1 on the test machine.

| Program | What happens |
|---|---|
| DirWork 1.62, EdWord Pro 6.0.1 | run, each its own screen in a desktop window |
| DiskMaster 2.5.30, TextEngine 5.3, Digital Quill's demo | run on the desktop (DiskMaster asks for a screen mode first) |
| Deluxe Paint V's demo | its screen mode window works (one mode only, as on AmigaOS) |
| FreePaint | runs, its own screen in a desktop window |
| Iconian 2.98 | ends at once: its classes (`chunkyimage.class`) are not installed; AmigaOS answers the same |
| Belle's Paint | writes the chips itself: `zine -t` |
| term 4.7 | starts, then stops: no serial.device in guest mode |

What it found, all measured or read before it was changed:

- **`GTLV_ShowSelected` with a string gadget** was not heeded: Deluxe Paint's box lay across its title bar. AmigaOS moves the
  string gadget right under the list, keeps the chosen row's text in it (from `GTLV_Selected` and from a click) and makes the list that
  much lower. The gadget must be exactly as wide as the list: else the list is refused. Without the tag no row is highlighted.
- **A list view is whole rows:** its height becomes rows x `GTLV_ItemHeight` + 4. A row is the font's 8 lines (ZINE's had 9), its arrows are
  8 high, in a list lower than 32 a quarter of it.
- **A string gadget lower than 14** keeps 8 lines for its text (12 high: 2 above it), its box the height asked for.
- **`AvailFonts` without a buffer** said 2 bytes instead of all it needs, so FreePaint "cannot load fonts".
- **An assign takes 12 folders** (it was four, and `LIBS:` begins with four, so a program's own could not be added). The table holds each
  path in a block of its own size: some 31 KB less for every running guest. `GetDeviceProc` goes through all of them (it stopped at three).

Checks: zine-guest-test's `gcalls` "list with its text", "list text's width", "fonts' room", "ten folders".

### 23.19 Words in registers, supervisor mode, pictures written by hand (2026-12-28)

Five programs from Aminet that ended by a fault, each looked at until its cause was known.

- **The upper half of a register is not the argument.** AmigaOS declares many arguments as 16 or 8 bits (`WORD`, `UWORD`, `UBYTE`, `BOOL`), and
  a program may leave what it likes above them. WallyWare's Klondike sets the size for `GetScreenData` with `move.w #190,d0`; ZINE read
  32 bits, copied over the program's stack and it jumped to 0. All calls were compared with the register types in the NDK's inline
  prototypes: some 115 C functions now declare those parameters as `s16`, `u16` or `u8`, so the compiler reads the low half alone and
  nothing is added to a call. A new call's parameters are declared the same way.
- **`SuperState` and `UserState`** exist: the program stays in user mode and its privileged instructions are done for it, as in a
  `Supervisor()` function (12.3). `SuperState` answers a value that is not 0 (0 says that it was in supervisor mode already).
- **Writes to INTENA and INTREQ** (`$DFF09A`, `$DFF09C`), the inline `Disable()` and `Enable()` of old programs, are dropped like one to
  DMACON (22.14). They do not hold off the guest's other tasks.
- **Page 0 is the guest's to write** with memory protection on (it was read only): the page is its own copy (12.3, ZINE-03), so nothing
  else sees it. AmigaOS without a debugging tool lets a write through a NULL pointer pass, and programs that do it run there. A Zenix
  program still ends at one.
- **`trap #1` to `trap #15` with the program's own handler** in page 0 (`$84-$BC`) work: the kernel gives vectors 33 to 47 to the guest, and the
  runtime enters the handler with the frame its `rte` takes (in 8 bytes `guest_fault` leaves free under the program's stack pointer). Programs made with Blitz Basic II have a `trap #1` and 8 bytes of line number at
  every statement, whose handler only steps over them: such a trap is replaced by a `bra.s` the first time it is met, so it costs nothing after that.
  `trap #0` with no system call's number in `d0` is the program's too since 23.27 (Blitz's run-time errors). Without memory protection the vectors are the
  machine's page 0, which Zenix does not use, and two such programs at once share them.
- **A lock's `fl_Volume`** (and `fl_Task`) was 0. FileMaster goes through it to the volume's name and wrote over memory not its own. Every
  lock points at the one entry of the volume Zenix: in dos's list, which now stays when the list is made again.
- **A process made by `CreateNewProc`** finds its stack's size at 4(sp), as the main program does, and `pr_ReturnAddr` is set for both.
- **A window over most of its screen is the screen** (22.13 had it for one window exactly as big). FileMaster has a backdrop window
  below the bar and a small one on it, and writes its lists into the screen's planes; those were covered by the window's own canvas. Now the
  backmost window draws on the screen's planes when it is half the screen or more (or the only one: 25.7), starts at a multiple of 16 and the bar is not in front
  of it. On a screen shown in a desktop window others may lie over it: the planes are then either *covered* (what is shown) or
  *bare* (the backmost window whole). `zd_enter`, which every drawing and reading call passes, asks for bare when it is that window's
  turn; the next flush puts the others back. What is under them is kept in the window's own canvas, so nothing is lost and the
  picture never shows the bare state. A screen of the display's own shows its planes at once, so there it stays with one window.
- **What a program writes into the planes itself is found** on a screen in a desktop window: nothing tells ZINE of it, so each shown line has a
  sum, looked at again when the program has been quiet for 10 ticks (`looks` in zscreen.c). Lines that changed are sent. A look waits
  at least 30 times its own cost, so it takes at most some 3% of the time; it is rarer while it finds nothing. So such a picture comes up to
  a second late.
- **A program that waits in a loop of its own** (AS-Quadrille and many old programs test the mouse button in `$BFE001`) calls nothing, and only
  calls showed what was drawn. Now the first change sets an alarm (`gx_watch` in gres.c): when it cuts the program's own code and nothing was
  shown for 25 ticks, the changes are shown from there. When every task waits it stops, so a program that waits as it should has at most
  one alarm a wait. The button itself is read from the chip: a mouse in the Amiga's own port, not one on USB.
- **A program with its own interrupt handlers** (CheckersConquest 2: `Disable`, then its addresses in `$64-$78` of page 0) waited for ever for
  interrupts that never come. The same alarm looks there, also after a `Disable`, and ends it with the line that names `zine -t`.
- **`DetailPen` and `BlockPen` of a window** were always 0. They come from `NewWindow` or `WA_DetailPen` and `WA_BlockPen`, -1 for the
  screen's. A proportional gadget without `PROPNEWLOOK` is drawn in them, in a border or not (measured on AmigaOS 3.2.1): trough
  `DetailPen`, knob and frame `BlockPen`. FileMaster's scroll bars are white by that.
- **Intuition's string gadget** has its text at the gadget's top, and clears one line of whole characters, whatever the gadget's height
  (measured on 3.2.1); it was in the middle of a cleared box, which only GadTools' is. GadTools' rounds the room above up (11 high: 2).

Checks: `gcalls over` (part s): "written over", "drawn under", "shown while busy", "moved over", "gone over"; "window's pens", "string's place"; `gcalls take` (own interrupt handlers). zine-guest-test's `gcalls` "lock's volume", "screen data's size", "words in registers", "superstate", "own traps", "process's stack", "chip writes".

### 23.20 Timer events for input handlers (2026-12-28)

AS-Quadrille (Blitz Basic) stood with an empty window: it adds an input handler (`IND_ADDHANDLER`), then waits in a loop for the
handler's first call, without a call of its own. On an Amiga that comes at once, since input.device passes every handler an
`IECLASS_TIMER` event ten times a second. ZINE's handlers now get them too, from the same alarm as the pretend interrupts
(`gx_input_tick` in ginput.c, called by `gx_ints`); no window event is passed in the middle of one. A program without a handler pays
nothing. The watch for pictures drawn without a call (23.19) starts when the program's first screen opens and when it
runs again after a wait, not only at a drawing call.

The same program opens a file with an empty name. `Open` of a folder gave a handle to read from; now it fails with
`ERROR_OBJECT_WRONG_TYPE` (212), as on AmigaOS 3.2.1 (measured).

Checks: `gcalls` "open a folder"; "input timer": ten events counted in a loop without a call, in 0.8 to 1.8 seconds.

### 23.21 The blitter in software (2026-12-28)

Many games of the 1990s (Blitz Basic's above all: AS-Quadrille, ShanghaiII; also Belle's Paint) open their windows and screens through
Intuition, call `OwnBlitter` and then write the blitter's registers themselves. The real blitter reaches all chip RAM, so
a guest cannot have it; memory protection ended such a program. Now the CPU does the blit, in the program's own memory.

- **The kernel** (`guest_access` in kernel/signal.c) notes each write to `$DFF040-$DFF07F` in a table of the guest's (`GUEST_BLIT`,
  `struct gblits`) and drops it. At one that starts a blit (BLTSIZE, BLTSIZH) the guest's handler gets vector 2. A 68040
  has the write in its write-backs; a 68030 stands inside the instruction, which only its RTE can end, so the trace bit brings the
  guest back right behind it. A 68060 and Emu68 run the instruction again: the guest reads the write from the instruction itself (MOVE,
  CLR and MOVEM in every form; on the 68040 MOVEM too).
- **The runtime** (`user/zine/gblit.c`) keeps the registers and does the blit at once: areas with all four channels, shifts, masks,
  minterms, modulos, descending, both fills, lines with their texture and one dot a row. A blit that would leave the program's own memory
  is an access error like any other. The blit is over when
  its instruction is; a wait on DMACONR reads the real chip's, busy only while the desktop itself draws. A blit into a screen or a window's picture is
  shown at the next drawing pass (`gx_blitted`).

**The mouse button in CIA-A's port** (`$BFE001` bit 6): these games wait for it in a loop without a call. The alarm that shows what
such a program drew (23.19) now also takes the desktop's events, ten times a second, and a press on one of the program's
windows or screens clears the bit in the guest's own page until a tenth of a second after it is let go. Nothing else of the hardware's
input is there (the port's second button, the counters in JOY0DAT).

**A window's first place** on the desktop (which moves it to a multiple of 8 pixels) no longer gives the program an `IDCMP_CHANGEWINDOW`,
only its new `LeftEdge`: since the alarm takes events, it came in the middle of the program's start.

**No interrupt in the middle of a trap or a blit**: the guest's SIGILL handler blocks the two timer signals. AS-Quadrille's vertical blank
server came during a blit and trapped itself, and the kernel gives no second SIGILL inside the first.

`tools/tests/zine/gblit.c` runs 750 random blits, the forms of the instructions, fills and lines and gives a checksum of each
kind. The same program on AmigaOS 3.2.1 (the emulator's real blitter) gave the reference sums; ZINE's on the 68030, 68040 and
68060 must be the same. `gblit show` blits a bar into its window and waits for the button: the bar's pixels and the click are checked
(part m).

Writes to Paula's channels (`$DFF0A0-$DFF0DF`) by a program that does not hold them are dropped like a colour, until the runtime has
got them for it (23.33): ShanghaiII blits its board and then plays its sounds by hand.

The same goes for POTGO (`$DFF034`), written before a look at the right mouse button.

**Two habits of Blitz Basic's programs** (AS-Quadrille). A tag list without `TAG_DONE`: ZINE's reading of a screen's tags ends at a word that
can be no tag (above 3 and without `TAG_USER`'s bit). A new screen opened with `SA_Behind` goes behind the screen in front also as a
desktop window; before, the loading picture was covered by the empty screen of the game.

**A colour that changes** no longer sends the whole picture of a screen in a desktop window: the shown lines are searched for the changed
pens (at most eight, not HAM) and the part that uses them is sent; the same colours loaded again send nothing. AS-Quadrille's blinking "Laden"
took 99% of the time while it loaded; it now loads in about a quarter of the time (FS-UAE's 68040). A program that polls is shown at most
every 2 ticks or twice what the last picture took, whichever is longer, so pictures take at most a third of its time (`gx_rest`).

The planes of such a picture are turned into colours 32 pixels at a time (`line32l`: a long of each plane, three passes of swaps, a look-up a
pixel): 1.7 times as fast as eight at a time, side by side in FS-UAE on the 68020 (236 -> 133 ticks for 640 x 512 in 16 colours), and a
quarter of the reads from chip RAM.

AS-Quadrille now runs from its loading picture to its high-score list. ShanghaiII opens and plays, but shows its board by a Copper
list of its own on a screen of 480 x 12: `zine -t` is for that one.

**Limits:** a fill without any source channel gives another pattern than the chip. The blitter's interrupt is not
raised, BZERO is the real chip's. BLTCON0L's and the ECS sizes work on every machine. Without memory protection the writes reach the chips, as before.

### 23.22 Nineteen more programs from Aminet: small games, tables and drawings (2026-12-28)

Thirteen ran as they were: 4Wins, MasterMind, Chess 2.0, the Fifteen game, Minesweeper, BizCalc, MicroChart, SchematiCAD, EClock,
Keyboarder, BlackJack, MultiCalc, and AmyFreeCell once its own font is installed (its InstallSJYGamesFONT; without it, it ends, as on AmigaOS).
Plotter needs `mtool.library`, which its archive names but does not hold. The other five open now too:

- **LogicSim: OpenLibrary's version.** It asks for mathffp.library with an address in d0. AmigaOS compares the low words, signed (seen
  on 3.2: 0xB960000 and 0xFFFFFFFF open version 47, 200 and 0x100C8 do not); so does ZINE, as a guest and with the whole machine.
- **Eddy: `RAM:Env`.** ENV: is that folder on an Amiga, and programs write `ram:env/NAME`. The folder RAM: stands for now has a link of that name.
- **Flashcards: `UnLock(GetProgramDir())`**, twice, and then the folder used again. The program's own folder's lock is kept.
- **DataEasy: a part that ends early.** Its overlay part lists two hunks, gives one and then a HUNK_BREAK; the program reads the
  second from the file by itself. The loader stops there and leaves the file at that place, instead of saying that the file is damaged.
- **Pairs: `SA_Interleaved`.** Such a screen has a row of each plane in turn, and `BytesPerRow` counts them all (seen on 3.2: 640 x 448 x 8: 640,
  the planes 80 bytes apart); a program that writes the planes itself counts on it. `BMF_INTERLEAVED` likewise for AllocBitMap, and
  GetBitMapAttr says both (BMA_WIDTH, BMA_FLAGS).
  Its **VGA mode** (Productivity, 640 x 480) was shown at half its width: on a multiscan monitor (VGA, EURO72, SUPER72) super-hires is the
  width in square pixels. And it sets **256 colours one at a time**: each had the whole screen searched for the places that show it (about 0.2 s
  each on FS-UAE's 68040); the search is now done once, before the next picture.

### 23.23 Twenty more: Copper colours, hardware sprites, trap handlers (2026-12-28)

Ten opened untouched. What stopped five of the others was in ZINE:

- **CD-Worm: a library in the current folder.** After LIBS:, OpenLibrary looks for the name from the current folder (seen on 3.2; not in
  the program's own folder or its `Libs`, and LIBS: wins).
- **Hp-10c: its own trap handler.** `trap #1` to `#15` with a handler in `tc_TrapCode` runs it as AmigaOS does: the vector's number, then
  the exception's frame, on a stack of 4 KB; its `rte` goes on after the trap. `move An,usp` and `move usp,An` in it read and set the
  program's stack. (It runs in user mode; without a handler a trap ends the program with its line, as before.)
- **AmiCAD: WeighTAMatch, and ParentDir without an end.** The weights are 3.2's: 32,767, less 32 for each line smaller, 128 for each
  larger, 4, 8 or 16 for a style asked for and lacking, 2,048, 512 or 1,024 for one too many (underlined, bold, italic); 0 for another
  direction or no designed size where it was asked for. ParentDir works from the whole path and ends at the top, which Examine
  calls "Zenix" (`ST_ROOT`): AmiCAD went up until its table was full, and past it.
- **AmigaGnuChess** opens once its two archives lie in one folder.
- **Solitaire Sampler: ViewPortAddress(0).** It asks before its window is stored. AmigaOS answers something that is not 0; ZINE answers
  the front screen's ViewPort. Then it wanted GELs: 23.24.

**User Copper lists** (`user/zine/ucop.h`, shared by the take-over runtime and zscreen.library): `UCopperListInit`, `CMove`, `CWait`, `CBump`,
`FreeCopList`, `FreeVPortCopLists`. A list in a ViewPort's `UCopIns` is read at `MakeScreen` and `RethinkDisplay`. Its colours are shown, in a window
and on a screen of the display's own; a move to another register is left out. (A list whose ViewPort's screen is a window changes the picture's lines, so
those lines are converted again.)

**Hardware sprites** (`GetSprite`, `FreeSprite`, `ChangeSprite`, `MoveSprite`): SimpleSprites 1 to 7, 16 lores pixels wide, in the colours 16 on, over
the picture of a screen in a window. Attached sprites (15 colours) and wide ones are not made. A screen of the display's own does not
show them, and says so once: displayd has only the pointer's sprite. A screen's ColorMap answers for 32 colours at least, as the sprites need them.

**Size:** zscreen.library 42,608 to 46,812 bytes, loaded only by a program that opens a screen.
**Checks:** `ggfx` (trap handler, parents, library here, font weights, no window, user copper: parts c and m of `tools/zine-guest-test.sh`), `gsmore`'s keys
u (part j: the colours down the screen, and gone) and s (`tools/zine-desk-test.sh`: a sprite over a window's picture, moved, gone).

### 23.24 GELs: Bobs, VSprites, collisions, AnimObs (2026-12-28)

Graphics' fifteen GELs calls (`InitGels`, `AddBob`, `AddVSprite`, `SortGList`, `DrawGList`, `RemIBob`, `RemVSprite`, `InitMasks`,
`SetCollision`, `DoCollision`, `AddAnimOb`, `Animate`, `GetGBuffers`, `InitGMasks`, `FreeGBuffers`) are in a library of their own,
`/lib/zine/libs/zgels.library` (`user/zine/libs/zgels.c`), loaded at the first one as zscreen.library is (guest.c `gl_glvo`): a program without
Bobs pays nothing. It draws through graphics.library, so a window's clipping, the screens and the canvas are as for any other drawing.

*Read:* the RKRM Libraries' chapter on sprites, Bobs and animation; the NDK's `graphics/gels.h`. *Seen:* what 3.2.1 does where the
book is silent, by the test program `ggels`, which prints the lists, the flags and a checksum of the planes after every call:

- A Bob is added before others at the same place. When a sequence turns, its next component is added at the old one's place, and the old
  one goes to -32767, -32767 until the draw takes it out.
- The background is put back in the reverse order of the drawing (`ClearPath`), all of it, before anything is drawn. `RemIBob` puts back its own only.
- A Bob waiting for its `After` is passed over; it follows as `Before` of the one it waited for.
- A double-buffered Bob's place, `SaveBuffer`, `ClearPath` and `BACKSAVED` change places with those in its `DBufPacket` at each draw's end.
- `InitMasks` makes `BorderLine` of the image's first Width x Height words only (a Bob's first plane).
- A plane `PlanePick` leaves out is set or cleared where the shadow is, with OVERLAY and without.
- `DoCollision` does not see a lower object that comes in from the left with its last word only. ZINE does the same: the programs know no other.
- An AnimOb's place is moved by its velocity first, then the velocity by the acceleration; places are rounded (+32, then a shift by 6).

**Other than 3.2.1:** without OVERLAY, a plane left out by `PlanePick` gets the shadow at the Bob's own place (3.2.1 puts it at the word before);
`SetCollision` refuses a number above 15 (3.2.1 writes behind the table).

**VSprites** are shown like the hardware sprites of 23.23, in their own colours, on a screen in a window; at most 32 at once, from `DrawGList` on (AmigaOS:
from the next `MrgCop`). `nextLine`, `lastColor` and `sprRsrvd` are not used: no sprite runs out here.

**Size:** zgels.library 5,652 bytes, zscreen.library 48,064 (46,812 before). **Checks:** `ggels`' 906 lines the same as 3.2.1's (parts m and f of
`tools/zine-guest-test.sh`; `tools/tests/zine/ggels.txt`); a VSprite shown and taken off (`gsmore`'s key v in `tools/zine-desk-test.sh`).

### 23.25 A patched call that guest mode lacks; LoadView (2026-12-28)

An AMOS game in a window showed an empty strip and stood still. AMOS patches graphics' `LoadView` with SetFunction and
calls the old one from its patch. For a call guest mode lacks, `g_SetFunction` answered the slot itself, which was by then a
jump to the patch: the patch called itself for ever. Now the answer is a small stub that remembers the slot
(`gx_missing_old`, gstub.S) and stops the guest with that call's name, as calling it unpatched does. This held for any
missing call a program patched.

`LoadView` itself, patched or not, now says what to do instead of only naming the call: "needs the whole machine (its own
display: LoadView at ...): zine -t NAME". A program calls it to show a picture through a Copper list of its own, which no
window can show. Zenith's Amiga Programs shows the line when the program ends. AMOS programs run with `zine -t` (d29 16.25).

**Size:** `/lib/zine/guest` 254,904 bytes.

**Checks:** `gcalls patch` and gmiss (now `QBlit`) in parts a and m of `tools/zine-guest-test.sh`.

### 23.26 A program's own Libs and Fonts, a missing library named, the program's console (2026-12-28)

What stopped five more programs from Aminet:

- **KaiClock and MoneyTracker: `keyboard.device`.** Their runtime (one game maker's, 1993) walks exec's device list for this name
  without looking for the list's end, so it never came back. The device is now on the list (it is not opened); its base is
  128 bytes, because the runtime writes at 61 and 112 in it to hold the keyboard.
- **Liga3 and CD-Datei: a library in the program's own folder.** An archive brings a `Libs` or `Fonts` folder whose files the
  reader was to copy to the system's. The two folders beside a program are now the last ones LIBS: and FONTS: look in, so such
  a program runs from where it was unpacked. **This is not what AmigaOS does** (23.23: 3.2 does not look there); a file found
  nowhere else is all it can change. Zenix's own libraries, the prefix's and the user's Workbench's still come first. (CD-Datei's
  `Libs` lies one folder up in its archive: `zine install` puts it right, or move it.)
- **A library that is found nowhere is named.** A program started from the desktop that closes without having opened a window or a
  screen, and asked for a library that is not there, ends with "closed without a window; not found: NAME (...)", which Amiga
  Programs shows. The last one it asked for is named: programs try the ones they can do without first or go on after them.
- **xfig: messages lost.** The start code of SAS/C opens a CON: window, makes it the process's console (`pr_ConsoleTask`) and opens
  `*` for its error output. `*` went to Zenix's terminal, and the window stayed empty. In a process without a CLI, `*` is now the
  console window the program opened last. (xfig itself also needs its libX11 files.)

*Seen* in FS-UAE (Zenith, 68040): KaiClock, MoneyTracker and CD-Datei (with its `Libs` beside it) open their windows. Liga3 finds its
library and then says that it needs the whole machine (d29 16.26).

**Size:** `/lib/zine/guest` 255,488 bytes.

**Checks:** `gcalls` ("assigns", "keyboard.device listed", "own Libs and Fonts") and `gneed` in part a, `gcon` ("star") in part k of
`tools/zine-guest-test.sh`.

### 23.27 Sound through audio.device, trap #0, a screen's own BitMap (2026-12-28)

**audio.device plays** (`gaudio.c`, moved out of `gres.c`). Until now it only gave out the four channels, for players that write
Paula's registers themselves (section 22). `CMD_WRITE` and the rest now work as well, and need no permission:

- The four channels are mixed in the runtime into one stereo stream of Zenix's sound server, 0 and 3 left, 1 and 2 right, so other
  programs' sounds go on. The stream has the first write's period; while that is over 360 it is halved. A sound at the
  stream's period is copied byte for byte, another is resampled (nearest byte).
- A write is replied when it has been *heard*, not when it was mixed (since 2027-01-02 one with another queued behind it a little
  earlier, so that two writes in turn leave no gap: d141-ahi.md 5): at most 32 ends are remembered, with the frame they fall on.
  `ioa_WriteMsg` and `ADCMD_WAITCYCLE` go the same way. `ADCMD_ALLOCATE`, `FREE`, `LOCK`, `FINISH`, `PERVOL`, `CMD_STOP`, `START`,
  `FLUSH`, `RESET`, `READ` and `AbortIO` are there; every channel has its allocation key.
- **How far ahead.** The server has two halves of 40 ms. The mixing runs from the alarm, and the kernel lets an interrupt that cut
  a call of the display server ask for nothing but the time (`-EBUSY`), so a call of more than a half leaves a hole. When the
  server says that one was late, the stream is opened again with halves 20 ms longer, 120 ms at most, for as long as the
  program runs (until 2027-01-02: the server fetches the sound itself now, and the halves stay at 30 ms, d141-ahi.md 5). A program with short calls keeps the short delay.
- With no stream to be had, the time passes in silence and the replies still come: a game goes on without sound.
- **A program that wants the chip** is still served first: at an allocation the runtime asks for the four channels and the
  chip, as in section 22. A program that asks for all four at once and may not have the chip is refused with the reason. Any other
  gets its channels for `CMD_WRITE` only.
- **Not as Paula does it:** four loud sounds on one side are cut at the top (8 bits a side); a volume or period changed by `ADCMD_PERVOL` is heard
  after what is already mixed; modulation (`ADKCON`) is not there.

**`trap #0`.** Zenix's system calls use it, and Blitz Basic II's run-time errors do too, with the text's address in `d0`. A guest's
`trap #0` with 0x10000 or more in `d0` is no system call and goes to the program (vector 32), through page 0 or `tc_TrapCode` like
`#1` to `#15`. TacyCacy now says "Can't Open Font", as it does on AmigaOS 3.2 without its font settings.

**A screen's own ViewPort.** A program that changes its screen's `RasInfo->BitMap` and calls `MakeScreen` and `RethinkDisplay`, or
graphics' `MakeVPort`, `MrgCop` and `LoadView`, gets that BitMap shown. While it is one of the program's own, the windows of
the screen are not painted over it: on the Amiga they are in the other BitMap, too. One with fewer planes has the rest empty; one of another
size is not shown, and said once. A View or ViewPort that is no screen's stops the program with the advice to use `zine -t`.

**Stack.** A program started as from Workbench has 512 bytes more than its icon asks for: DataM_II compares what is left when
it begins with that number and closed at once.

*Seen* in FS-UAE (Zenith, 68040): BeachBirds (1987) with its picture, colour cycling, birds and sound; DataM_II opens. In BeachBirds'
recorded sound (18 s) 92 holes of up to 120 ms before the longer halves, one or two of about 6 ms after.

**Size:** `/lib/zine/guest` 259,940 bytes (4,452 more), zscreen.library 48,840.

**Checks:** `gcalls patch` (now `QBlit`) and `gcalls view` in parts a and m, `gaud` in parts p and q, `gcalls` ("a task's own traps"), `gsmore`'s key b in part j of `tools/zine-guest-test.sh`.

### 23.28 Requesters with gadgets, a missing assign, keyboard.device's requests (2026-12-28)

Aminet programs that ZINE had never met were run, 27 of them: 12 needed nothing. What stopped the others:

- **PennyWise: `Request`.** A program's own `struct Requester` with gadgets was refused until now (section 22), and programs from the
  1.3 days ask their questions with one. It is now shown (`gx_req_open` in `gintui.c`): a window without a border of the runtime's
  own, at the Requester's place over its window, drawn as Intuition draws it (the back filled, picture, border, text, gadgets;
  `PREDRAWN` and `USEREQIMAGE` too; `POINTREL` at the pointer, kept inside the window). For the program there is only its window: the
  messages come to that window's port with its address and with coordinates from its corner, it stays active, and the
  requester's window is not on the screen's list. A gadget with `GACT_ENDGADGET` ends it (`GADGETUP`, then `REQCLEAR`). Keys and
  clicks no gadget takes are the program's only with `NOISYREQ`. The gadget calls with a requester argument find the right
  window, also when the argument was left out. One without a size stays what it was, a window held still.
- **For the desktop** it is a part of its window: `WF_PART` keeps it off the list of windows, and `WS_OVER` has the display server raise,
  lower, hide and show the two together. (Asked for by the guest after each click it came too early: the manager raises the
  clicked window last.) The guest moves it when its window has moved. *Not there:* a double click's requester
  (`SetDMRequest`), and it is not cut at the window's edge.
- **PennyWise: a packer that flickers.** It writes `$DFF102` while it unpacks. That write is dropped like the colours'.
- **Schedule!: an assign its installer would have made.** An unknown volume or assign is the program's own folder when that has the name
  or holds what is asked for, as in the whole machine. Said once, as it is a guess. A program that closes without a window after
  one that was not found ends with a line that names it.
- **PowerCalc: the 68881's bits.** It looks for them in `AttnFlags`. A 68040's or 68060's own FPU now sets them too, as AmigaOS does.
- **keyboard.device** takes `KBD_READEVENT` and `KBD_READMATRIX` now (23.26 only listed it). The keys are the ones the program's
  windows get; none is held down once they lose the focus.

*Seen* in FS-UAE (Zenith, 68040): PennyWise past its two requesters, PowerCalc's graph, Schedule!.

**Size:** `/lib/zine/guest` 263,688 bytes (3,748 more).

**Checks:** `ggad` (a requester shown, typed in, moved with its window, ended by its button) in parts b and m, `gcalls` ("keyboard.device read",
"keyboard.device aborted", "packer's flicker", "own folder as a volume") in part a of `tools/zine-guest-test.sh`.

### 23.29 The CPU command, a View of the program's own (2026-12-28)

- **`CPU` is built in** (`gcmd.c`): some programs run it at their start. It prints the line AmigaOS's prints ("System: 68040 FPU
  (INST: Cache) (DATA: Cache)"), and `CHECK NAME` returns 0 when the machine has that part, 5 when not. The switches do nothing:
  caches and the MMU are the kernel's.
- **`GfxNew` for a ViewExtra** is what a program asks for that builds a View of its own (Calgor). It got 0 before, and Calgor
  ended without a word. Now the runtime's line says that it needs the whole machine and names `zine -t`, as with `LoadView`. Other
  kinds still get 0.

**Size:** `/lib/zine/guest` 264,496 bytes (808 more).

**Checks:** `gexe` ("cpu") in part x, `gcalls new` in part a of `tools/zine-guest-test.sh`.

### 23.30 Aztec C's start, any number of files open, locale.library's flag (2026-12-28)

Another 26 Aminet programs ZINE had never met. 13 needed nothing; these were stopped:

- **AMaster, IFSLab, STScan: Aztec C.** Every program built with that compiler resets the FPU as it starts, when `AttnFlags` says there
  is one: `frestore` of a null frame inside a `Supervisor()` function. Since 23.28 the 68881's bits are set, so they all ended with
  "a privileged instruction". `frestore (An)+` of a null frame and `fsave -(An)` are now carried out (the frame a long, as on
  the 68881 and 68040, on every CPU). The registers are left as they are.
- **CodeWar: 32 files open.** The picture datatype keeps each picture's file open; a Zenix process has 16 descriptors. Of the files
  opened by name, 8 hold a descriptor now. Past that the one used longest ago is parked: its descriptor closed, its
  place kept, and opened again when it is used next. A rename is followed; a file deleted while open keeps its descriptor.
  Devices are never parked. The system's own limit of 64 open files counts only the 8.
- **ARTIKELFinder: `lb_SysPatches`.** It takes a locale.library with that word zero for none at all. It is set now, as in AmigaOS.

Natural stops: PIXX Master, Atoms3, Blobz, SplatterPaint and BangBoo drive the display themselves (`zine -t` runs SplatterPaint and
BangBoo); 80Questions, MasterGrabber, FotoBestellung and CRobots each want a library that is not there, and the last line names it.
*Seen* in FS-UAE (Zenith, 68040): AMaster, IFSLab, STScan, CodeWar, ARTIKELFinder.

**Size:** `/lib/zine/guest` 265,320 bytes (824 more).

**Checks:** `gcalls` ("many files", "locale patches") in part a and `gfpu` in part f of `tools/zine-guest-test.sh`.

### 23.31 A GadTools gadget the program widens (2026-12-28)

TweakWB makes its checkboxes wider after GadTools made them, so that a click on the text counts too. GadTools drew the box when the
gadget was made and keeps it that size; here it became as wide as the row and pushed the text aside. Buttons, checkboxes and
cycle gadgets are now drawn at the size they were made with, and only the clicks follow the program's. Compared with
AmigaOS 3.2.

**Size:** `/lib/zine/guest` 265,364 bytes (44 more). **Checks:** `ggad` ("widened") in parts b and m of `tools/zine-guest-test.sh`.

### 23.32 Tool types without an end (2026-12-28)

Another 37 Aminet programs ZINE had never met; most open their windows as they are. One was stopped by ZINE:

- **Chaos (an address book)** copies its icon's tool types to an array of its own, with room for exactly as many as there are and
  none for the 0 at the end. `FindToolType` then takes the text behind the array for an address. On AmigaOS that reads
  something harmless; here memory protection ended the program. An entry that is no memory (`TypeOfMem`) now ends the array.
  Seen beside AmigaOS 3.2, where it runs.

Natural stops: Pcb, FLeagues, WBTRIZ, DiamondBOX and CyberShutDown want a library or a font that is not there and say so (or the last
line does); scrabble is a Shell program without an icon and fails when started as from the Workbench; supertv, without its TV card's
library, gives back a message port it never made; Casino and AsciiArtPro4 drive the display themselves.

AmigaColoringBook stopped at its music's timer: 23.33.

**Checks:** `ggfx` ("tool types without an end") in part m of `tools/zine-guest-test.sh`.

### 23.33 Players that never ask audio.device (2026-12-28)

The replay routine many games and tools of the 1990s carry (ProTracker's "CIA" player) asks for a timer of CIA-B, then for one of
CIA-A, puts its interrupt there and writes Paula's registers. It never opens audio.device. Guest mode had only CIA-A's timer B for
it, so such a program said "Error allocating CIA timers", and its writes to Paula were dropped.

- **Any of the four timers, one at a time**, under memory protection: the registers a program sees there are its own page, the
  period is read from the chip and timer it took, and the kernel's real timer (`GUEST_TIMER`) is the same one for all. Without
  protection the others are Zenix's clocks, so there it is CIA-A's timer B alone, as before.
- **Paula's registers passed on** (`GUEST_CHIPS` 2, `paula_put` in kernel/signal.c). The program's writes stay access errors, and the
  kernel does those to `$DFF0A0-$DFF0DF`, and the sound's bits of DMACON, INTREQ and ADKCON, for it. The rest of the chips' page
  stays closed: a Copper list still ends the program with the hint to `zine -t`. A 68030 and a 68040 have the value in their
  frame; a 68060, Emu68 and MOVEM on a 68040 give the guest vector 2, and the runtime reads the write from the instruction (as the
  blitter's, 23.21) and hands it over with `GUEST_PAULA`.
- **Who gets it**: a program that takes a timer has the channels before its first interrupt, because the player waits in that
  interrupt for Paula to begin a sound. One that writes a channel's register without a timer (from the vertical blank, or by hand
  as ShanghaiII does) gets them at the runtime's next look, so its first notes are lost. They come from the sound server as
  audio.device's do (22.1), by the same rule (root and the group zine, never `MMU=STRICT`), and go back with the timer or the
  program. Busy or not allowed: said once, the timer refused as taken, the writes dropped as before. A program that asks
  audio.device after all gets the whole page as before.

AmigaColoringBook now plays, then loads a View of its own and is told that it needs the whole machine.

**Checks:** `gplay tracker` (a timer of CIA-B's at 100 a second, Paula written by word, long, byte and MOVEM, the channel's own interrupt
bit, the Copper register at the end) in parts q (68040), f (68030, 68060) and p (no protection) of `tools/zine-guest-test.sh`.

### 23.34 Programs for graphics cards, and more big blocks than regions (2026-12-28)

(In Zenith on a deep screen the library has modes and exact colours since 2026-12-30: docs/d137-zine-rtg.md. What follows is what it does
elsewhere.)

**cybergraphics.library** (41.1, 5,256 bytes, `/lib/zine/libs`, loaded when a program opens it). Programs written for graphics
cards open it even when a screen of pens would do, and ended without it: SAB (a MUI address book) and Bubbles (a game).

- `WritePixelArray`, `ReadPixelArray`, `ScalePixelArray`, `WriteLUTPixelArray`, `FillPixelArray`, `InvertPixelArray`,
  `MovePixelArray`, `ReadRGBPixel` and `WriteRGBPixel` draw into any RastPort. A true colour becomes the nearest pen of the screen's
  ColorMap; where no pen is near, a 4 x 4 pattern of two pens. Its tables (15 KB) are made at the first drawing call,
  not carried in the file.
- `GetCyberMapAttr` tells the truth: no BitMap is the card's (`CYBRMATTR_ISCYBERGFX` 0), with its real depth and size. The mode calls
  answer "none" and `LockBitMapTags` 0, so nothing is given an address of pixels that are not there. A program that insists on
  16 bits a pixel says so itself (DiamondBOX: "Need 16Bit+ display").

**Big blocks.** A guest has 15 of its 16 memory regions for its arenas and for big blocks (over half an arena), one each. Bubbles asks for more than
15 of those and was told "no memory" with 72 MB free. When 4 or fewer are left, a new region is as big as what the program
already holds (at most a quarter of the free memory), and big blocks share it.

**Checks:** `ggfx` ("cybergraphics": each call by a pen's own colour, read back; "cybergraphics says no"; "many big blocks": 24 of 40 to
63 KB) in parts b and m of `tools/zine-guest-test.sh`.

### 23.35 Two benchmarks: AIBB 6.5 and StoneBench 1.99 (2026-12-29)

The partner wanted their numbers in Zenith beside AmigaOS's. Neither got as far as a number at first. What they needed:

- **A task that is woken while it runs** was put on the ready list twice when it then changed its own priority, and waited
  for ever (AIBB). `switch_to` marks the running task as running also when it stays the one that runs.
- **An IntuiText's own font** (`ITextFont`) is used by `PrintIText`, by gadgets' texts and by `IntuiTextLength`; it was always
  topaz 8 before.
- **A window's RastPort and `IFont` have the font its screen was opened with** (RKRM Libraries, table 3-4), else the default font.
- **The system time has microseconds**: `GetSysTime` and `TR_GETSYSTIME` count the E-clock instead of the 100 Hz ticks.
- **A read at `$B80000`**, where a CD32 has its Akiko, gives what an empty page gives (kernel/signal.c), as chip RAM's do
  (22.14): programs look for the chip there.
- **Whole-machine mode**: `AllocEntry`, `FreeEntry` (shared with guest mode, `bmem.c`) and `GetProgramDir`.

**What does not work:** AIBB's "CPU Clock" and "FPU Clock" say "InfMHz". It starts CIA-B's timer A by hand with the interrupts off,
runs a loop and reads the timer; a guest's CIA page is its own memory, where nothing counts. Its tests use timer.device.

**Checks:** `gcalls` ("no Akiko", "a woken task runs"), `ggfx` ("own font", "fine time") and `gsmore` ("window font") in
`tools/zine-guest-test.sh`; `zcalls` (the three calls) in `tools/zine-emu-test.sh`.

### 23.36 Ordinary memory comes from fast RAM first (2026-12-29)

A guest's chip arena is larger than the block it was made for, and `AllocMem` without `MEMF_CHIP` or `MEMF_FAST` could be given
the room left in it: slower memory on a real Amiga, and chip RAM that a later chip block then lacked. AmigaOS's own memory
list puts fast RAM first. So does `zx_AllocMem` now: such a block is asked for as fast, a new fast arena is made before the
room beside a chip block is used, and chip RAM is taken only when Zenix has no fast RAM left (or the machine has none).
A block asked for as both chip and fast still gets nothing.

**Check:** `gcalls` "fast first" (part `m` of `tools/zine-guest-test.sh`).

### 23.37 Drawing through graphics.library made faster (2026-12-29)

AIBB beside AmigaOS 3.1 on the same emulated 68040 showed where ZINE's drawing lost: its processor tests ran at about 93% of
AmigaOS's speed, its drawing tests at 12 to 35%. The program's place was sampled during each test, and what was found:

- **Lines** were drawn a pixel at a time, each with its own clipping and its own walk over the planes. `line` (bdraw.c) now
  looks at the clip once: a level solid line is a fill, a line wholly inside goes one plane after another with its place
  and bit carried along (`plane_line`), one wholly outside costs nothing, and only a line that crosses the clip's edge goes
  the old way. The pixels are the same ones: old and new were compared over six million random lines (every mode, pattern,
  mask and direction, missing planes, with and without a clip). Shared with whole-machine mode; about 1 KB more code.
- **Text**: a glyph's bits were gathered one by one and each row of eight pixels clipped by itself. `strip8` clips a strip of a
  glyph once and draws it a plane at a time (compared with the old way over a million and a half random texts).
- **Scrolling** a window's own picture up or down went through a copy; the rows now go straight, in the right order.
- **One pixel** (`WritePixel`) in a window with no clip region and nothing over it takes a short way (`gx_dot`) that looks the
  window up once. A layer's window is remembered from the last call.
- **A program's own RastPort without a layer**, on a window's BitMap, marked the whole window as changed at every call. Its
  coordinates are the canvas's, so the part drawn is marked.
- **The pause between two pictures** of a program that draws without waiting is twice the last picture's cost, now up to a
  second (it was half a second, so a large window's pictures took over half the time), and holds also when the alarm shows
  them (`look`).

| AIBB 6.5, FS-UAE's 68040 (proportions only) | AmigaOS 3.1 | Zenith before | now |
|---|---|---|---|
| EllipseTest, seconds | 6.35 | 47.12 | 5.8 to 10.3 |
| LineTest, lines a second | 1475 | 184 | 825 to 960 |
| WritePixel, pixels a second | 11630 | 2701 | 6185 to 6308 |
| TGTest (text), characters a second | 1834 | 568 | 819 |

(The range is how many of the window's pictures fell inside the test.)

**What is left:** showing a large window's picture, which takes the display server longer than the drawing takes the program.

**Checks:** `ggfx` "lines" (150 lines and pixels of every direction, pen and mode, clipped at two edges, beside the same worked out in
the test; a RastPort without a layer), its "shapes" and "scroll" as before.

### 23.38 Messages and task switches without a system call (2026-12-29)

StoneBench's own numbers for exec (`os.msg`, `os.taskswitch`) were 12% and 17% of AmigaOS's on the same emulated 68040. A guest's
tasks switch inside the runtime, without the kernel, but every wait and every look at an empty port asked the kernel up to
eight times: the clock (three or four times), the display's port, and the clock again around a flush with nothing to show.

- **The desktop is looked at once a tick** (`gx_pump`): what comes in is dated in ticks of 10 ms, so a program that polls, or two tasks
  that send each other messages, look once in each. The idle loop still looks every time (`gx_pump_now`), and so does a program
  that waits for a screen buffer's messages (21.1). A timer request for no time at all is answered when it is sent.
- **The clock is in the guest's own memory**: `GUEST_TICKS` names a long where the kernel writes the ticks at each one that finds the
  guest running (one test in `sched_tick`). After another
  process has run it is behind until the next tick. An older kernel refuses, and the clock is asked for as before.
- **A flush with nothing drawn** does nothing (`gx_flush_all`), and `Wait` runs the pretend interrupts only when there are any
  (`gx_ints_poll`).

| StoneBench 1.99, FS-UAE's 68040 (proportions only) | AmigaOS 3.1 | before | now |
|---|---|---|---|
| `os.msg`, thousand messages a second | 6.89 | 0.80 | 3.38 |
| `os.taskswitch`, thousand switches a second | 18.24 | 3.13 | 9.74 |
| `os.alloc`, thousand a second | 10.71 | 6.61 | 6.71 |

(The numbers before were in a window, the ones now in the text console's guest mode.)

### 23.39 A program's pens into the desktop's, a line at a time (2026-12-29)

On a desktop of up to 16 colours a custom screen in a window is turned into the desktop's pens by `zscreen.library` (`win_flush`), and an
ordinary window's canvas in the program's own pens by the display server (`DPY_CANVAS` with a map). The library went pixel by
pixel, plane by plane, about a thousand instructions for 16 pixels; the server went pen by pen for each 32.

`display/penmap.h`, shared by both, works out one formula for each plane written: the XOR of ANDs of the planes read that gives the
mapped pen's bit (its algebraic normal form). A line whose pens are all below 4 is then written a plane at a time, often a plain copy or
inversion of one plane; below 16, 32 pixels cost the eleven ANDs and a few XORs; above that, 32 pixels are turned from planes to
bytes, looked up, and turned back.

| The part turned (FS-UAE, the stock A1200 with 4 MB fast; proportions only) | before | now |
|---|---|---|
| 640 x 200, 4 colours | 3.85 s | 0.09 s |
| 320 x 200, 4 colours | 1.92 s | 0.05 s |
| 400 x 180, 8 colours | 2.90 s | 0.21 s |

**Checks:** one and a half million random lines (1 to 8 planes read and written, any map, widths of an odd word) beside the same worked
out a pixel at a time, on the PC; the pictures of the custom screens in a window (`tools/zine-guest-test.sh`, parts `s` and `m`).

**Not changed:** a true-colour desktop (a graphics card), where a screen's planes become colours and the server stretches
them: 0.32 s and 0.42 s for 640 x 200 on the emulated 68040.

### 23.40 Pictures on a true-colour desktop, memory, and the calls made most (2026-12-29)

- **A screen's planes into colours** (`line32l`): 32 pixels of one pen, the most of most screens, are its colour written, without
  turning the bits over. AIBB's screen full of lines, 640 x 200: 0.32 s before, 0.27 s now; an almost empty 320 x 200: 0.16 and
  0.08 s (FS-UAE's 68040, proportions only). The server's part (0.42 s) is as before.
- **`AllocMem`** passes over a region that has less free in all than is asked for, without walking its chunks; `FreeMem` looks its region up once.
- **`gexec`, `bmem` and `bcore` are compiled for speed** (`GQOPT` in the Makefile; the rest of the runtime stays small): 4.5 KB more in
  `/lib/zine/guest`. StoneBench beside the table of 23.38: `os.alloc` 6.72 to 7.35, `os.msg` 3.39 to 3.66, `os.taskswitch` 9.73 to
  10.59 (thousand a second; AmigaOS 10.71, 6.89, 18.24).
- **Checks:** two million random lines beside the old conversion, on the PC, no difference; `tools/zine-guest-test.sh`.

### 23.41 Messages and task switches (2026-12-29)

- **The lists' four calls** (`Remove`, `RemHead`, `AddTail`, `Enqueue`) are inline where the task and message code uses them;
  the current task's record is remembered (`gt_of`), as the last one before it, instead of looked up in the table.
- **What every call asked on its way out** (a task to switch to, a break to pass on, a timer that is due, a window to send) is a
  test of a few words first; the work is called only when there is some. Windows drawn into are counted by one flag (`wdirty`),
  so nobody walks the list of windows to find none.
- **StoneBench beside 23.40:** `os.msg` 3.61 to 4.96, `os.taskswitch` 10.62 to 14.51, `os.alloc` 7.33 to 7.37 (thousand a second;
  AmigaOS 10.71 for alloc, 6.89 for msg, 18.24 for taskswitch, all on FS-UAE's 68040: proportions only).
- **Checks:** `tools/zine-guest-test.sh`.

### 23.42 Thirty-three more programs (2026-12-29)

Picked at random from Aminet and started as from the Workbench in a Zenith session. What did not work and was ZINE's:

- **mathffp's `SPCmp` answered the wrong sign** (Graph3D scaled its axis until the number overflowed, and quit). Its condition
  codes compare d0 with d1; its answer in d0 is the other way round, +1 when d1 is the larger. The manuals disagree about it:
  measured on Kickstart 3.1 and 3.2, all twelve calls over a table of numbers. An overflow now sets V too, as there.
- **`ENV:Sys/font.prefs`** is there from the start (topaz 8 for icons, system and screens, what the screen has): BackdPattGener
  takes the height of its rows from it and had none. Made once, in the prefix's `SYS/Envarc/Sys`; the user's own stays.
- **audio.device opened for no channels** (`ioa_Length` 0) gives an allocation key as well, as its autodoc says (Physiognomik
  called the device missing without one).
- **A window that opens smaller than its own smallest size** (Satellites: 220 lines, at least 300) keeps the size it opened
  with; the desktop made it bigger than its picture and showed neither.
- **The public screen's ViewPort** has its `Modes` (HIRES), as its mode id says.
- Not ZINE's: InScript reads its window's screen before it has opened one; Colors, snakes, SKemoCAD, easyplay and GoldenWing
  write to the hardware and are told so (`zine -t`); AvidGUI wants candogfx.library.
- **Checks:** `tools/zine-guest-test.sh` (ggad's math, ggfx `font prefs`, gaud `key only`, gcalls `small window`),
  `tools/zine-emu-test.sh` (zcalls).

### 23.43 Twenty-nine more programs (2026-12-29)

As 23.42. Sixteen worked at once; four need the whole machine and say so. What was ZINE's:

- **Pictures larger than 8192 lines or pixels** (`AllocRaster`, `AllocBitMap`) were refused: TileFall keeps its tiles in a strip
  9600 lines high, PhotoAlbum asks for a BitMap 16400 pixels wide. The limit is what the BitMap's own numbers hold now. An
  interleaved BitMap whose rows would not fit in `BytesPerRow` is made as an ordinary one.
- **A program that loads its own code** (PPlot: a small loader reads the rest into memory it allocated) and then waits in a
  loop without a call was never shown what it drew: 23.19's look at the screen came only when the alarm cut one of the
  program's hunks. Any code in the program's memory counts now, except the libraries loaded from files (`gx_in_lib`).
- Not ZINE's: East (compiled with PCQ) clears the top byte of an address when it is started from an icon, which only works
  where addresses have 24 bits; ReadDisk is a Shell program; WBArmy, CBAdress and SoftBoot ask for a font, a library and a
  Kickstart file of their own.
- **Checks:** `tools/zine-guest-test.sh` (ggfx `big pictures`; gblit's window is now shown from a loop in memory of its own).

### 23.44 Twenty-seven more programs (2026-12-29)

As 23.42. Nine worked at once (among them CUIWin, MultiRename, McAgenda, LanguageTeacher and PlayCDDA, which says rightly that there is no
scsi.device), and five Shell tools; three AMOS programs need the whole machine. What was ZINE's:

- **`StartNotify` and `EndNotify`** (`gnotify.c`) only answered no. SunWindow, and any program that follows its settings file, asks for
  them. Zenix has no call that watches a file, so its number, size and date are looked at twice a second while every task of the
  program waits, and the program is told (a message or a signal, `NRF_WAIT_REPLY` and `NRF_NOTIFY_INITIAL` as documented) when
  the file has stopped changing. Dates go by whole seconds: a folder's names are compared too, read again only while its date is
  fresh. Not seen: a file rewritten within one second at the same size, and a file changed inside a watched folder.
- **Reading and writing a console by packets** (`ACTION_READ`, `ACTION_WRITE`; PlayMud): a program that waits for keys and for
  something else at once sends a read and goes on. It is answered when there is something to read (at most eight wait; a ninth
  waits in the call), and with 0 when its window is closed. A console window's handle has a port of its own (`gx_cport`), the packet's
  `fh_Arg1` says which window; the window's program tells without waiting whether a line is there (`ZC_POLL`).
- Not ZINE's: ASCIITable, viewbmp and PaletteDeck ask for libraries of their own (`gtlayout`, `vilintuisup`, `cando`), am for MultiUser;
  UL writes to an address that is not its own.
- Open: AmiCFA (a CanDo deck) stops with "No window open" at its file requester, PlayMud ends by itself (there was no
  `bsdsocket.library` for a guest then: section 25).
- **Checks:** `tools/zine-guest-test.sh` (gcalls `notify`, `notify signal`, `notify wait`, `notify ended`; gcon `packets`, `read at close`).

### 23.45 Thirty-two more programs (2026-12-29)

As 23.42. Fifteen show their window at once (Etiketti, MBE, MartinsReader, Gleichung, Orm, Whelpz Info, ConFile, SpeedInfo, ...); three
AMOS programs need the whole machine and say so; five ask for a file of their own. What was ZINE's:

- **`MEMF_24BITDMA`** (ACDPlay asks for it, for a SCSI command) found no memory, as no region said it was that kind. Chip RAM always is, so
  such a request gets chip RAM, as on an Amiga without other memory below 16 MB.
- **A folder's date** (Zenix's own fault, found by `StartNotify` on a folder): ext2 set it only when the folder grew by a block or got or
  lost a subfolder. Every new, removed or renamed name sets it now, at most one more write a second
  (`tools/ext2-host-test.sh`, the seven operations).
- Not ZINE's: FRANTICFREDDIE writes to an address of its own choosing, 2Runes to the Copper's registers; D_Engine needs DOOM's
  `doom.wad`; UHC-GUI needs UHC Tools.
- **Checks:** `tools/zine-guest-test.sh` (gcalls `memory for DMA`), `tools/ext2-host-test.sh`.

### 23.46 A task that only computes: the guest's own tasks take turns (2026-12-29)

3.2 left it for when a program needs it: the CPU went from one of the guest's tasks to another only when the running one waited or
made a call. AmyInfo (a clock with a meter of the free time) starts a task at the lowest priority that counts and never calls
anything, so its own window never got the CPU back.

- **How:** while more than one task exists the alarm of 23.19 comes at least every 10 ticks (100 ms) until every task waits. When it
  cuts the program's own code, the runtime does what its idle loop would (`Delay`s, timer requests, vertical blanks, the
  desktop's events), and if a ready task is better than the running one, or its equal, the program goes on in `gx_preempt`
  (gstub.S) as if it had called that where it was cut: every register, the condition codes and the FPU are kept on its own
  stack, it goes to the end of its priority's queue, and the next one runs. The switch itself is the ordinary one.
  Since 2027-01-02 what interrupts have sent is delivered there first, so the task an interrupt wakes runs at once; while a better task is
  ready and cannot be let in, the next look comes after 2 ticks, not 10 (d141-ahi.md 5).
- **Not then:** under `Forbid` or `Disable`; in the runtime or a library; in a hook or a method that one of those called (its
  return address is on the stack: they are not made for a second task coming in), in an interrupt. Then at a later alarm.
- **The FPU:** fp2 to fp7 and fpcr are kept for each task at every switch, as AmigaOS does; two tasks that both computed shared them before.
- **`tc_Switch` and `tc_Launch`** are called, with exec's `Quantum` and `Elapsed` as they would be.
- **The MemList** has two more headers at its end that say what chip and fast RAM the machine has (`gx_mem_show`): a program that adds
  the list up found only the arenas it had been given, and AmyInfo divided by a chip RAM of 0. Nothing is allocated from them.
- **`SetRGB4` with values over 15** (TopYahtzee gives 0x10 to 0xA0): AmigaOS 3.1 shows `v | v << 4`, the low 8 bits (measured on the test
  Amiga: 0x84 as 0xC4, 0x64 as 0x64). ZINE took the low 4 bits.
- **`SetFont` leaves `rp_TxSpacing` as it is, and `DrawImage` draws every plane whatever the RastPort's mask** (both measured on 3.1).
  TopYahtzee gives `SetFont` its ViewPort for the RastPort; the spacing ZINE cleared there was the screen's mask, and its title was
  not drawn.
- **Checks:** `tools/zine-guest-test.sh` (gcalls `a task that computes`, `turns`, `tc_Switch, tc_Launch`, `MemList`, `SetFont, DrawImage`; gscreen `rgb4`).

### 23.47 Thirty more programs (2026-12-29)

A fourth random batch from Aminet, started as from the Workbench. Half of them ran as they were (among them Cathedral, BeamSolver, Hawk,
Oslide, Toptile, CheckItOut, ListDIZ, Surveymem). What the others showed:

- **A stray read does no harm** with memory protection on. IntuiCookie reads the time in seconds as if it were a text's address, WordPad
  a BPTR as if it were a pointer; on an Amiga such a read gives whatever is there, and the program goes on. Now the page of 22.14 (the
  guest's page 0, read only) is shown at any address that is not the program's own, but for the hardware's (`$A00000-$FFFFFF`: what waits
  for a chip there would wait for ever). At most 64 pages of it a program, chip RAM not counted; the kernel's log names the first. Nothing of
  another's memory is seen. A write, an instruction fetch and a locked access end the program as before, and so does `MMU=STRICT`.
- **`CloseWorkBench` answers yes** while the guest has no window on the desktop, as AmigaOS does; the desktop stays. It said no always, and
  Paradroid II asked for every program to be closed. (It then shows its own View: `zine -t`.)
- **The default font's name is in the program's memory**, and so is the public screen's: `OpenDiskFont` looks whether a name is memory
  (`TypeOfMem`), and refused the name Cheat had from `GfxBase->DefaultFont`.
- **IntuitionBase's old end**: 1.3's structure went on with its own copies of ExecBase and GfxBase (at 96 and 100); SoundEditor takes
  graphics.library from there. (On a real 3.1 something else is there, measured, and the program cannot run.)
- **`IsInteractive` of what is no file handle** is no.
- **Not ZINE's:** SPlayer (its own font is not in its archive), Pengo, Wonderland, impsbru and Eurochart (the whole machine), PlaySID and MyCLI
  (no AmigaOS program, a damaged file), PatchMan (`serial.device`), PARpro and Molec3D (a library to be given: 24).
- **Checks:** `tools/zine-guest-test.sh` (`gpeek` in part m; gcalls `CloseWorkBench`, `names and bases`).

### 23.48 A hundred and sixty more programs (2026-12-29)

Five more random batches from Aminet, started as from the Workbench. More than half ran as they were (among them Serious Backgammon,
Blitz 31, Chezy, Snakes, bBaseIII, VIB, GSD, Geodesik, SnakeByte, JSplit, IoTools, CatTrap, Trapezik, MLink, DGraph, SeaHaven,
AmIndex, SceneManager, Gui4Cli, SSG, Pranger, cHEXx, Tottogol, Ocqua, MemTest, PCalc, GraphX, MBq, NameGame,
RistiNolla, Vokabi 2, Zaphod, AddressAssist, MandelPAUG, View 3.2, SysMon, Samotnik, DevsMan). Of the last thirty 25 did, with nothing
changed for them. What the others showed:

- **A library that starts the old way.** The start code of Kickstart 1.3's disk libraries makes the library, puts it on the list and
  answers any number (`diskfont.library` 33.16: 1). ramlib finds it on the list then, and so does ZINE now, in both modes
  (`zr_init_file`): the last one with the RomTag's name. The number was taken for the base (AGGerman, which brings that library).
- **`AttachCxObj` leaves no 0 in d0.** It answers nothing by the autodoc, but Blitz Basic's commodities code looks (Viewfonts: "Could not
  add hotkey").
- **Room on a process's stack.** `CreateNewProc`'s stack has 8 KB of the runtime's own below it, as `AddTask`'s has (22.6); `tc_SPLower`
  is where the program's part ends.
- **The guard counts only for a task that is on that stack.** Messlabor goes over to a bigger stack of its own and keeps its texts at the
  bottom of the old one; it was stopped for an overflow.
- **A lock given back twice** is left alone the second time (nVmDIZ): `fl_Task` is the volume's port only while it is a lock.
- **A program that draws every frame keeps its speed.** `WaitTOF` showed all that had changed each time, so where a picture costs a second
  (a palette flash of a whole true-colour screen window: Bones) the program took a second a frame. When the last picture cost more
  than 4 ticks, the next one in `WaitTOF` comes after as long again, and what changed between is in it. Any other wait shows
  everything first, as before, and the watch of 23.19 shows the last picture of a program that then only computes.
- **There is always an active window.** `IntuitionBase`'s `ActiveWindow` was 0 until the program had one of its own; on AmigaOS it is
  then the Shell's or Workbench's. A program compiled with ACE Basic takes its RastPort and screen from it at the start and ends
  without a word when it is 0 (EyeCandy, Mapper). It is now a window of the Workbench screen's size, on no window list; what is drawn in it is
  not shown.
- **`AddPort` leaves the list's type byte.** The port's message list is made new, but its `lh_Type` was written too; FileMaster 1.2 keeps its
  port in 32 bytes with `console.device`'s name right after it. In both modes.
- **`KCON:`, `KRAW:`, `KON:`** (KingCON's names) open the same windows as `CON:` and `RAW:` (RexxCD).
- **`PackStructureTags`, `UnpackStructureTags`** (utility.library; AnimMaker).
- **Not ZINE's:** TypoGrapherFix, DropIt, fim and DagensTV (files or a handler missing), Presenter, rpgbbs and PFS3ud (a library to be given: 24),
  QED and VEd (no serial or midi), ArtOfBreakingHeads (`AMOS.library`), SaveBB (`trackdisk.device`), WBStars and WBSnow (they draw behind the
  Workbench's icons), MultiK, GFMaster, Dump_Manager, Atomic Food Chess, Maxwell, GOX2, TimeBomb,
  PowerMeter, CheckersConquest, Tetris, ATOMS and RDSGen (the whole machine), Turbogroove and Punter (the whole machine), HAMCu (a copper list on the Workbench screen), Ambassador (it only starts from the Shell), SayMore,
  303Edit and MultiClock (`translator.library`, `gtlayout.library`, `narrator.device`).
- **Checks:** `tools/zine-guest-test.sh` (gcalls `an active window`, `an old library` with `gold13`, `a short port`, `a lock given back twice`, `a small stack`, `a stack left`,
  `PackStructureTags`, `AttachCxObj`; gcon's windows as `KRAW:` and `KON:`). The frames left out were seen with Bones, not checked by a test.

### 23.49 A library's own helper task does not keep the program (2026-12-29)

AnimMaker wrote why it gave up, ended, and its guest stayed: one of the MUI classes it had loaded had started a process that
waits for ever. On AmigaOS such a helper belongs to the library, which stays in memory. In guest mode the libraries live in
the program's own process, and that ended only with its last task (14.5), so the whole program stayed in memory, unseen, and
ZINE's last lines and its window for a missing file (24) never came.

- A task or process whose code lies in a library from a file is that library's helper (`gt.lib`, set where every task is
  made). When the main task has ended and only helpers are left, the guest ends with the main task's status; so too when a
  detached task is the last of the program's own. While a window is open the helpers keep it, for it may be theirs.
- *Limit:* a library that goes on with work it was given (a sound playing on) after the program ended is cut off.
- **Checks:** `gold13` starts a task that waits for ever; `gneed` and `gcalls` open it and must end all the same.

### 23.50 CanDo's programs (2026-12-29)

A program made with CanDo (PC-Kauf, AmiCFA) carries its pages in its own file, as a hunk, and closed at once. Two things:

- Started from the Workbench it finds that hunk by its process's `pr_SegList`: a BPTR to an array whose fourth element is the
  program's segment list (the AmigaDOS Manual, the RKM's file system example). It was 0. Every process has the array now, in
  guest mode and with the whole machine (`z_segarray`, right behind the Process).
- Its interpreter keeps the condition codes with exec's `GetCC` and gives them back with `SetSR(flags, 0x1F)`, then branches
  on them. The guest's `SetSR` did nothing. It sets them now; a traced call keeps them too.
- **Checks:** gcalls `pr_SegList` and `SetSR, GetCC`.

### 23.51 A backdrop window under the screen's title bar (2026-12-29)

Scrubber and PED open a backdrop window as big as their screen and leave the title bar in front of it. Scrubber draws on the
screen's own RastPort; PED takes the address of its window's planes and writes into them by hand. 22.13 left such a window
out, because the bar lies over it, so it kept a picture of its own: Scrubber's drives were painted over, PED's text never seen.

- Such a window has the screen's planes too now, from its opening. What it draws is divided at the bar (`gl_begin`): the part
  below it goes on the screen, the part under it into the window's own canvas (`gx_under`), as AmigaOS's layers keep what is
  hidden. `ShowTitle(FALSE)` shows it.
- *Limits:* a pixel read back under the bar is -1; a scroll does not carry the lines from below the bar in under it; the bar's
  own lines written by hand stay only until the bar is painted again.
- **Turns that never came** (23.46): a task that computes was not cut when its stack held an old return address of the runtime's, left
  there by a call long over: any call by address in the runtime counted as "called from here". It calls the program by address in
  two assembly files only, and only those count now (`gx_caller`).
- **Checks:** gcalls `under the bar`, `the bar stays`, `by the window's BitMap`, `behind the bar`, `turns`.

### 23.52 Programs that end first, and what an Amiga forgives (2026-12-29)
- **A main task that ends while a process of its own lives on** (Perverter): its stack was freed by the code still running on it. A
  block that is all of its region goes back to Zenix at once, so the next read of the stack was a fault. The stack is now freed by
  whoever runs next (`bury` in gexec.c).
- **`DateToStr` with text fields never set** (TMD): on an Amiga the text goes to where no memory is; a field that is not memory is
  now left out.
- **TRAPV, CHK and a division by zero** (MemoMile's per cent of the free memory overflows above 21 MB): the kernel gives vectors 5
  to 7 to the guest. The task's own handler (`tc_TrapCode`) has them first; without one TRAPV goes on with the next instruction, the
  other two end the program with a line that says which it was.
- `ZINE_GDEBUG` says where a jump to nowhere came from.
- **Checks:** gcalls `trapv`, `a date to nowhere`; `gdet` (part a).

### 23.53 lowlevel.library: the joystick and the keys (2026-12-29)
Games of the CD32's time (Klotz) read the ports and the keys through `lowlevel.library`. A copy of Commodore's own, from a Workbench,
takes the keyboard's interrupt from `ciaa.resource` and cannot work beside a desktop.
- **`/lib/zine/libs/lowlevel.library`** (`user/zine/libs/lowlevel.c`), before any other of the name: `ReadJoyPort` (port 1 the
  joystick, port 0 the mouse), `SetJoyPortAttrsA`, `GetKey`, `QueryKeys`, `AddKBInt`, `AddVBlankInt`, `AddTimerInt` and its
  start and stop, `ElapsedTime`. It uses only the calls programs have: `input.device`, `keyboard.device`, the CIA's resource.
- **The joystick in port 2 for every guest:** its directions were there to read (`$DFF00C`); its fire button is in CIA-A's port, which
  is a page of the guest's own. The kernel's tick now keeps bit 7 there as the real one (`sched_tick`), for games without the library too.
- *Limits:* the keys are those of the program's own windows; a CD32 pad is a joystick (red and blue only); a timer
  faster than 1.4 ms comes at 50 Hz, and only for who may play music (22); `GetLanguageSelection` says English; one interrupt of each kind.
- **Checks:** gcalls `lowlevel ports`, `lowlevel interrupts`, `lowlevel time`, and with a desktop `lowlevel keys` (the stick at rest: no test moves one).

### 23.54 A string gadget's cursor, a text of -1 characters (2026-12-29)
Seen beside AmigaOS 3.1 with the same program (WordSearch and its `req.library`): `ActivateGadget` leaves the cursor where the
program's `BufferPos` says (the start, when it says nothing), not at the text's end; `Text` with a count of -1 (counted by a register
that `RawDoFmt` gives back unchanged) draws nothing. **Checks:** gcalls `text of -1`; the typed fields of the parts with windows.

### 23.55 gameport.device (2026-12-29)
`/lib/zine/libs/gameport.device` (`user/zine/libs/gameport.c`), loaded at the first `OpenDevice` as `clipboard.device` is: unit 1 the
joystick in port 2, unit 0 the mouse as the active window has it; the controller's kind, the trigger, `GPD_READEVENT` for a
direction, a button or the timeout, `AbortIO`. While a read waits, a vertical blank server looks at the port 50 times a second; else nothing
runs. *Limits:* a kind another program set is not known (each program has the device to itself); the pointer is not taken from
the desktop. **Checks:** gcalls `gameport`, `gameport time`.

### 23.56 d1 after dos.library's file calls (2026-12-29)
`Close`, `UnLock`, `Read`, `Write` and `Seek` leave 0 in d1, in both modes (`zcf.i` `CFZ`). AmigaOS 3.1 leaves 0 after `Close` and
`UnLock` and a small number after `Read` and `Seek` (measured with a program that prints the registers); the leftovers of ZINE's own code were
addresses. Tanx sets only the low word of `Delay`'s ticks after a `Close`, and slept for weeks. **Checks:** ghello (d1 after `Close`).

### 23.57 Seek past the end of a file, a trap after a missing library (2026-12-29)

- **Seek** to a place past the end (or before the start) answered as Unix does: allowed. AmigaDOS answers -1 with
  `ERROR_SEEK_ERROR` and the place stays, and programs ask that way whether a file has ended (Blitz Basic's `Eof`: Buttonz
  read its settings' last byte again until the memory was full). As on AmigaOS now; the take-over mode was right already.
- **A trap instruction without a handler** after a library was not found, before any window: StormC's startup ends so without
  `wizard.library`. It was said to need the whole machine; it counts as an end by a fault now, so the missing file is named and
  the window of 24 asks for it.
- **Checks:** `ghello` (part a and m).

### 23.58 BltPattern leaves what its mask leaves out (2026-12-29)

`BltPattern` through a mask was drawn as `BltTemplate`, so with JAM2 (a RastPort's usual mode) the pixels outside the mask got
BgPen. It is an area fill: they stay as they are, and the pattern of `SetAfPt` counts within the mask. Chess 2.02's pieces stood
in black boxes; compared with the same program on AmigaOS 3.1. A pattern of several planes counts as one plane, as in `RectFill`.
**Checks:** gcalls `bltpattern jam2`, `bltpattern pattern`.

### 23.59 Windows on a screen in the old look (2026-12-29)

A screen opened without pens (`OpenScreen`, no `SA_Pens`) is black and white for its windows on AmigaOS 3.1: every line in one pen.
Measured there: an active window's borders are filled with the screen's BlockPen, its gadgets drawn in pen 0 and its title in
DetailPen; an inactive one's borders are pen 0, all else BlockPen; the window's own DetailPen and BlockPen are not used. The
DrawInfo's pens are the screen's two and 0 for BACKGROUNDPEN. ZINE drew shine on shine, so the close gadget was gone and the depth
gadget half there; the screen's own depth gadget is on pen 0 too. **Checks:** gcalls `old look`.

### 23.60 Insert after a list's end (2026-12-29)

`Insert(list, node, &list->lh_Tail)` adds the node last on AmigaOS 3.1 (tried there). ZINE wrote the end's missing successor's
`ln_Pred`, which is address 4: ExecBase was gone, and the program ended in a later call (EZP@ger, when it opened its second
library). `ZINE_GTRACE` now says when address 4 has changed, and `ZINE_GDEBUG` what stands at an illegal instruction and on
the stack. **Checks:** gcalls `insert at the end`.

### 23.61 A window's size changed by its program (2026-12-29)

`ChangeWindowBox` and `SizeWindow` are held to a window's limits (`WindowLimits`, `WA_MinWidth` and its like) only when it has a
size gadget; without one a program may give its window any size (tried on AmigaOS 3.1). A guest window without a size gadget was
fixed for the desktop too, so Tetrapuz, which opens a window of 16 x 17 and then makes it its real size, stayed that small.
Now the runtime holds the windows with a size gadget to their limits, and what a guest asks for itself is within the desktop's
limits from then on: a fixed window is fixed at its new size (the user still cannot size it). **Checks:** gcalls `changed box`,
`changed box, own screen`.

A program started as `zine -w ./NAME` got `./` in the name of its folder, which is a folder's name on an Amiga: Band did not find
the libraries beside it. The name is given without it now.

### 23.62 asl.library's requesters fill their window (2026-12-29)

The file requester laid its list out for at most 40 rows, the font and screen mode ones theirs for one size, whatever size the
program asked: the rest of the window was empty (Gui4Cli). The list now fills the size asked for, or remembered, held to the
screen. Still not there: a size gadget on them.

## 24. A missing library or font: choose the file (2026-12-29)

Approved by the partner the same day (docs/decisions.md). A program that needs a library or a font nobody has can be given
it by hand: ZINE does not carry every library there is.

- **When it asks.** Many programs look for a library and do without it, so a miss alone says nothing. ZINE asks when a program
  started as from the Workbench (`zine -w`) ended without having opened a window or a screen (its own "I need X" requester does
  not count) and the runtime has the name of a library or a `FONTS:` file that was not found: the last one asked for, as in
  23.26. A name found after all in another folder does not
  count (MUI looks for an add-on class in three), then the one missed before it is named; screen calls that open no screen do
  not count as one (AnimMaker, which wants `InfoText.mcc`). That is a guess, and the window says what is known: "closed at once. The last file it asked for ... was not found".
- **A program that ends by a fault** has often called a library it did not get and did not look (AmiTOTOGOL's `wizard.library`,
  AmNetController's `Icon.mcc`). It can say nothing itself, so the guest keeps the last name in a file of `T:`
  (`gone.PID`, `gx_gone_tell`; gone again once there is a window or a screen), and `zine`, which waits for it, takes it and prints
  "ended by a fault; not found: NAME" and starts the same window. A jump to an address where no memory is counts as a fault too
  (`gx_nowhere`); it was said to need the whole machine.
- **Where it asks.** In a window when the program was started from the desktop, that is when its error output is no terminal
  (Amiga Programs and the Amiga menu read it through a pipe). In a terminal or the text console the line is all there is:
  "not found: NAME (if you have it: zine add FILE)". `zine -g` prints it too, for a program that ended with 10 or more.
- **How.** The guest runtime starts `/lib/zine/need STATUS NAME PROGRAM [FILE...]` and hands its place to it
  (`sys_exit_handing`, as login does, D18), so the program's memory is free while the window waits and `zine`, still the
  desktop's child, waits on for it. The window is the kit's (3 KB, loaded only then), its file chooser the kit's. The file must
  have the name asked for. Then `zine add`, and `zine -w PROGRAM FILE...` in the same place again. Closed: the program's own
  status. Without a desktop, the kit or memory: as before.
- **`zine add FILE...`** (the prefix tool): a library, class, gadget, image class or datatype (a hunk file, by the end of its
  name) into `SYS/Libs` and its folders (MUI's add-on classes, `.mcc`, `.mcp` and `.mui`, into `MUI`), a font's `.font` file with the folder of its sizes into `SYS/Fonts`. A file already
  there is replaced (this one was chosen), through a new file and a rename. Listed in `Installed/added`: `zine list` shows
  them, `zine uninstall added` takes them all out again. An archive is refused with a pointer to `zine install`.
- **muimaster.library**: the window names the package `openmui` beside the choice.
- **Not done:** a "do not ask again". (A missing assign: 26.3; a window first, a library too old: 28.)
- **Checks:** `tools/zine-desk-test.sh` (the window, a wrong file refused, the right one kept, the program started again, the
  file listed and taken out), `tools/zine-guest-test.sh` part a (the line in a terminal, also after a fault: `gfall`) and part d (a font added, then
  opened by a program).

## 25. The network for a guest: bsdsocket.library (2026-12-30)

Approved with the browser route (docs/decisions.md 2026-12-14: "bsdsocket over Zenix's network"). Amiga programs reach the
network through one library, `bsdsocket.library` (AmiTCP's interface, version 4; Roadshow, Miami and Genesis have the same). A
guest gets ZINE's own, `/lib/zine/libs/bsdsocket.library`, over Zenix's sockets (D19): the machine's one network, no
second TCP/IP. Written from Roadshow's public autodoc and headers (names, numbers, documented behaviour), never from its code.

- **A base for every opener**, as AmiTCP has it: a copy of the jump table with the opener's own table of sockets (numbers from
  0), `errno`, `h_errno`, signals and answers of `gethostbyname`. `CloseLibrary` closes its sockets.
- **No call stops the other tasks.** A guest's tasks share one process, so a Zenix call that waits would stop them all, their
  windows too. Every Zenix socket is therefore non-blocking, whatever the program asked for; a call that has to wait puts its
  descriptors on a list and `Wait`s, and the runtime's one idle wait (12.4) looks at them together with the display's port. A
  name lookup is a socket too (`SOCK_RESOLVE`), so it waits the same way. A task that computes or polls (`SetSignal(0, 0)`)
  has its sockets looked at once a tick, where its window's events are.
- **Waits end** by the socket, by a time limit (`SO_RCVTIMEO`, `SO_SNDTIMEO`, `WaitSelect`'s), by `WaitSelect`'s signals, or by
  the break signal (Ctrl-C, `SBTC_BREAKMASK`): then `EINTR`, and the signal is still set, as documented.
- **Numbers.** Zenix's sockets speak Linux's values, AmiTCP BSD's: `errno`, `SOL_SOCKET` and the `SO_` options, `MSG_DONTWAIT`,
  `FIONBIO` and its like, and the length byte of a `sockaddr` are translated both ways.
- **Events** (`SBTC_SIGEVENTMASK`, `SO_EVENTMASK`, `GetSocketEvents`; `FIOASYNC` with `SBTC_SIGIOMASK`): an event is told once
  and again only after the call that belongs to it (`recv` for `FD_READ`, `accept` for `FD_ACCEPT`, a `send` that would have
  waited for `FD_WRITE`).
- **Limits, said here:** Zenix gives a process 16 files, so a guest has about 10 sockets at once (then `EMFILE`), though
  `getdtablesize` says 64, which is what programs size their sets by. No urgent data: `MSG_OOB` is sent as ordinary data, never
  received. `ReleaseSocket` hands a socket to another task of the same guest only. `gethostbyaddr` knows this machine's own
  addresses, no others. No raw sockets for an ordinary user (D19). Roadshow's extensions (packet filter, interface and route
  calls, `getaddrinfo`) are not there: the `SBTC_HAVE_` questions say so.
- **`zine -t`** has none: Zenix, and its network with it, stands still meanwhile.
- **Checks:** `tools/zine-guest-test.sh` part n: `gsock`'s calls against two echo servers outside the Amiga (TCP and UDP), on the
  stock A1200 and the 68030 with protection, and Ctrl-C in a waiting call.

### 25.1 What DCTelnet asked for besides

DCTelnet, a telnet program for BBSes with a screen of its own, was the first goal.

- **A device in a file.** It draws its terminal through a console device of its own, `ibmcon.device` in DEVS:. `OpenDevice` of a
  name the runtime does not have loads `NAME` from DEVS: or the path given (`gx_dev_file`), makes its base by its resident tag as
  a library's, and calls its Open, BeginIO, AbortIO and Close vectors. At most eight. Its Open may put a base of its own for that opener into
  `io_Device`, as `ibmcon.device` does: the calls go to the base the request names. Never from a real Workbench's Devs: those
  drive hardware. `zine add` puts a `*.device` into SYS/Devs.
- **All sixteen signals.** Workbench's reply port in the guest was made on the program's task and took signal 31, which the
  program asks for by number. On AmigaOS 3.1 (measured) a program has all sixteen at its start, `AllocSignal(-1)` gives 31, 30,
  29 in that order. The port has no signal now.
- **`InstallLayerInfoHook`** keeps the hook and gives back the one before. It is not called: a guest's screen has no ground
  behind its layers to fill.
- **`LockLayerInfo` and `LockLayers`.** DCTelnet 2 draws its text itself: it locks and writes into the bitmaps of its window's
  ClipRects. While a small window lay over its own, what it wrote there was lost when that closed. The locks now make the planes hold
  the large window whole (23.19's *bare*) until the next flush.
- **The active window on a screen of the program's own.** When it closes, the one that had the keys before it gets them back, as
  documented (RKRM Libraries, Intuition Windows); none had them, so DCTelnet's terminal was deaf once its "Connecting" window was gone.
  A window that draws on its screen's planes (22.13) was not made active until something else was asked of it. `ActivateWindow` works on
  such a screen; on the desktop the user says who has the keys.
- **Its fonts.** A PC board's art needs an IBM font, chosen in the ASL font requester. The archive's `IBM` 11 has a default glyph
  whose place is just past its row; the reader refused the whole font, where AmigaOS reads on into the next row. A glyph may run
  past its row now, never past the file. The requester offered 11 first (sizes sorted as text) and showed no row as chosen: 15.4.
- **On the emulator's fast mode** a call to the test board sometimes ended in "Connection timeout" while the PC was busy: lwIP gives
  up after 21 seconds of the Amiga's, which pass there in less than one of the PC's. Not seen at any other time.
- **Checks:** `tools/amifont-host-test.sh` ("default-past-row"); `gexe` started as an icon (signal 31 is free); `gcalls over` ("activatewindow", "active again", "locked under").

### 25.2 The title bar of a borderless window, a string gadget's pens (2026-12-30)

MiniIRC, an IRC client on a black screen of its own, had its contents nine lines too high and no title, and what was typed was not
seen. Both were measured on AmigaOS 3.1 with one program that prints every pixel of the frames, run there and here; the two agree in
every pixel but the letters' own shapes.

- **A `WFLG_BORDERLESS` window with a title (an empty one too), a close or depth gadget or a drag bar has a title bar.** Its
  `BorderTop` is the font's height + 1, the other borders stay 0 (the right one 18 with a size gadget). Without any of them it is 0.
  The bar is filled from line 1 to one line above its end and leaves the first and last column free; the title is at 4, 1. The
  gadgets are as high as in a window with borders, so they hang two lines over the bar, and answer there.
- **An ordinary frame** had a few corner pixels in the wrong pen: the top right one, the inner edge's at the top right, and the lower
  edge of the close and depth gadgets.
- **A string gadget's text is in pen 1 on pen 0**, whatever the screen's and the window's pens are. ZINE took the DrawInfo's text pen, which
  is `BlockPen` or `DetailPen` on a screen in the old look: black on black there. GadTools' keep the DrawInfo's.
- **Checks:** gcalls `borderless`, `borderless bar`, `string pens`.

### 25.3 Packets to an open file (2026-12-30)

AmIRC loads itself: it reads its parts by five `ACTION_READ` packets sent at once and unpacks one while the next is read, as AmigaDOS's
own asynchronous readers do. It started, asked and waited for ever. Two things were missing:

- **An open file has a handler.** Its `fh_Type` is the port `gx_fport` (gdosm.c), its `fh_Arg1` names the handle; it was 0 before, which
  on AmigaOS is `NIL:`, whose handle keeps the 0. A packet put on that port, or sent by `DoPkt` or `SendPkt`, is done at once and answered:
  `ACTION_READ`, `WRITE`, `SEEK`, `SET_FILE_SIZE`, `EXAMINE_FH`, `COPY_DIR_FH`, `PARENT_FH`, `FLUSH`, `END` (the handle itself goes with
  dos's `Close`), and what the volume's port answers (23.9), `ACTION_INFO` new there. The descriptor is in `fh_Buf` now.
- **`AllocDosObject(DOS_STDPKT)` answers the DosPacket**, as the autodoc says, not the StandardPacket it lies in: the packet had no
  message, so no answer ever came. A `DOS_FILEHANDLE` has its `fh_Pos` and `fh_End` -1.
- **Also looked at:** AmiFTP opens its window at 192 x 117 on AmigaOS 3.2 too. Opened and drew at once: WookieChat, AmiGemini, GoFetch,
  Charon, AmFinger, AmiTradeCenter, AmigaMap, AmiPOP, ArLan, Apartee. Grapevine wants `socket.library` (another network), Iris `bgui.library`.
- **Checks:** gcalls `file packets`, gboopsi's packet.

### 25.4 Where a second process's stack lies; a hunk end too many (2026-12-30)

- **A child's stack lies above its maker's.** Reloj said "Stack Overflow" as soon as it started its second process. SAS/C's
  stack check compares the stack pointer, in every process of the program, with the bottom of the main process's stack. On AmigaOS
  a later stack usually lies higher, as the first free place is taken from the bottom of memory. With memory protection Zenix hands memory out from
  the top, so every later one lay lower. The main stack is now taken with 64 KB free above it, given back at once, and `stack_above`
  (gexec.c) looks for a child's stack in the arenas above the maker's, then in a region of its own, which falls into that gap. Without
  room above it lies anywhere, as before. The same for `AddTask`.
- **A `HUNK_END` with no hunk before it** is passed over: the file was refused as damaged. `moire`, from 1985, has them.
- **Checks:** `ghello` ("its stack lies above the first's"; its file ends with one `HUNK_END` too many).

### 25.5 The screen mode requester's gadgets (2026-12-30)

WindowBlender asks for a screen's mode, size and colours at once; ZINE's requester had only the list of modes and answered with the mode's own
size and the most colours it has. The answers were measured on AmigaOS 3.1 with one program that opens it in ten ways:

- **`ASLSM_DoWidth`, `DoHeight`, `DoDepth`, `DoOverscanType`, `DoAutoScroll`** give their gadgets, below a shorter list.
- **What the program asks for (`InitialDisplayWidth`, `Height`, `Depth`) is what it gets back**, also without a gadget to change it, until the user
  chooses another mode or overscan type: then the mode's own size. The depth stays, at most the mode's and `MaxDepth`, at least `MinDepth`.
  Where the program names no size or depth AmigaOS answers 640 x 200 in 4 colours; ZINE answers the mode's own size and the
  screen's depth, or the most the mode has.
- **Which modes:** those with the properties of `ASLSM_PropertyFlags` and `PropertyMask`; without them only the ones a Workbench can have
  (`DIPF_IS_WB`), so no HAM and no extra-halfbrite; those with fewer planes than `MinDepth` are left out; then `ASLSM_FilterFunc`.
- **Not done:** `ASLSM_CustomSMList` and the window with a mode's properties (`InitialInfoOpened`).
- **Checks:** `gasl` ("with every gadget", "another mode chosen").

### 25.6 What a program says to the debug port (2026-12-30)

`RawPutChar` was dropped. Libraries and ports from other systems say there why they give up (biniax, an SDL game: no graphics card mode).
With `ZINE_GDEBUG` each line is said on the error output, as "debug: ..."; without it the call does nothing, as before.
**Checks:** `gcalls view` ("the debug output").

### 25.7 A strip of buttons on the program's own screen (2026-12-30)

LightView opens a borderless window over the bottom 50 lines of its screen, with eight gadgets that have no imagery, and draws the
picture of the buttons through the screen's RastPort. The buttons were black: the window had a canvas of its own (it is less than half the
screen), and drawing a gadget marks its place and a little around it as changed, so the empty canvas was put over the picture.

- **A window alone on its screen draws on the screen's planes, whatever its size** (22.13, 23.19). With a second window the half still
  counts: each change of turn copies what lies over.
- **A gadget that draws nothing marks nothing as changed.**

**Checks:** `gcalls` ("a strip's picture").

### 25.8 A font that lies beside the program (2026-12-30)

Ishid-o-matic's archive has `narrowpenguin.font` and its folder beside the program, for its installer to copy to FONTS:. The program ended with
"OpenFont failed!". The program's own folder is now the last one FONTS: looks in, after its `Fonts` (23.26). As there, AmigaOS does not do this; it can only
find what nothing else has. **Checks:** `gcalls` ("own Libs and Fonts"). Only when a whole font is there: 29.24.

### 25.9 A label's pens (2026-12-30)

SoundPlayer's requests were empty: its IntuiTexts carry pen 0 and it leaves the colour to the class. Measured with a test program on AmigaOS 3.1:

- **`itexticlass`** draws the whole chain of `IA_Data` in `IA_FGPen` and JAM1; the texts' own pens and mode are not looked at.
- **`IA_FGPen`** is 0 in every image that was not given one (it was 1 here).
- **`frbuttonclass`** draws a `GA_IntuiText` in TEXTPEN, selected in FILLTEXTPEN, and JAM1. **`buttongclass`** draws its image only, never a label.
- **`IM_FRAMEBOX`** leaves 2, 4, 6 and 8 pixels at the sides and 2, 2, 3 and 4 above and below, for `FRAME_DEFAULT`, `FRAME_BUTTON`,
  `FRAME_RIDGE` and `FRAME_ICONDROPBOX`: a button around "HI" is 24 x 12 (it was 20 x 10).

**Checks:** `gboopsi` ("texts' pens").

### 25.10 A process's arguments, and more modes in asl's list (2026-12-30)

`CreateNewProc` gives `NP_Arguments` to the new process in a0, their length in d0, as a copy of its own (SDL starts its threads so; it was 0).
asl's screen mode window lists up to 48 modes (16 before), as a graphics card's come after the chips' (docs/d137-zine-rtg.md).
**Checks:** `ghello` ("child's arguments"), `tools/zine-card-test.sh`.

### 25.11 A program that asks the CPU what it can do (2026-12-30)

GrafX2 runs an instruction only the Apollo 68080 has, with a handler in `tc_TrapCode` that notes the failure and steps over it. The task's handler
now gets the vectors 4, 10 and 11 (an illegal instruction, line-A, line-F) as it got traps and divisions (23.23, 23.52); without a handler the
program ends with its line, as before. **Checks:** `gcalls` ("instructions the CPU lacks").

### 25.12 The damage of a window that grew (2026-12-30)

An installer's window (InstallerLG, a MUI program) grew for a longer text and kept its buttons cut in half: MUI looks at `LAYERREFRESH` in the
layer's flags before it draws anything for `IDCMP_REFRESHWINDOW`, and the bit was never set. It is set when a window grew (not with
`WFLG_NOCAREREFRESH`) and cleared by `EndRefresh(window, TRUE)`; the whole window counts as damaged. **Checks:** `gcalls` ("damage after growing").

## 26. An archive's installer script, and an assign nobody made (2026-12-30)

Approved by the partner ("Zine should handle install scripts, like wine does.", docs/decisions.md); 5.3 item 4 foresaw it.
Counted over about 2,090 Aminet archives: some 250 hold a script in the Installer's language (most ask for a folder, make folders, copy
files and libraries; 43 write to `S:User-Startup`, most of those an `Assign`; 93 run a command).

### 26.1 The interpreter
**InstallerLG** (github.com/sodero/InstallerLG, AROS Public License 1.1), built from its own repository at a pinned commit by
`tools/installerlg-build.sh`, as OpenMUI is, and never committed here. An optional package `installerlg`:
`/lib/zine/installer/Installer` and its licence; it needs the package `openmui` (its window is a MUI program). `C:` gets
`/lib/zine/installer` as its second folder, so `C:Installer` and an icon's default tool `Installer` find it, after one of the user's own in
the prefix's `SYS/C`. Commodore's own Installer is not ours to ship.

### 26.2 `zine install` runs the script
- **Which.** After unpacking (15.3), in the program's folder, then beside it: a text that has "install" (not "uninstall", "deinstall") in its
  name and calls one of the language's own functions (`complete`, `copyfiles`, `copylib`, `welcome`). With several (a language each) `Install`
  itself, then one with "english" in its name, then the first; how many there are is said, and `-s SCRIPT` takes another. A Shell script
  (`Install` for `IconX`) is not run.
- **How.** The unpacked folder stays where it is (`Work/.inst-PID`) and the script is started there: `zine -w Installer SCRIPT` in a window when there
  is a desktop and MUI, else, on a text console or with `-t`, `zine -g Installer SCRIPT NOGUI` with its questions in the console and no connection
  to the desktop (`ZINE_DISPLAY=none`: the console keeps the screen). The interpreter is started by its full path. The prefix's lock is not
  held while the script runs (its window may stay open for long); a second install of the same name is refused by the notes file.
- **Without the package**, or with `-c` ("copy"), as before: the files are copied by 15.3's rules, and a line says that there is a script and
  which package runs it. A script that put nothing in place leaves nothing; a line says so and names `-c`. The exit status is the script's: `-w`
  answers 0 always, so the runtime writes its own (`# rc N`) into the notes.
- **What it may touch.** Only the prefix (`SYS:`, `Work:`, `ENV:`) and `T:`/`RAM:`, judged by the path as the kernel resolves it (`..` and links do
  not lead out). `ZINE_INSTALL=FILE` in the environment (the prefix tool sets it) makes the guest runtime (`user/zine/ginst.c`), and the
  commands it starts, refuse to write, make, rename, delete or link anything elsewhere. Reading is as ever. It is a guard against a
  script that means well (an `askdir` on `Zenix:`, a `delete` with a wrong path), not a prison: guest code shares its process with
  the runtime (12.1), so an archive is trusted as far as its programs are.
- **What went where.** The runtime notes each path in FILE (`Installed/.log-NAME`): `+` nothing was there, `=` something was, `*` a folder something
  else filled (`lha x` into a new folder), `>` a rename. **The first word on a path decides** whose it is: a script that deletes a file and
  writes it anew (InstallerLG writes beside, deletes, renames) does not make the user's file its own, and a renamed folder takes what is
  known below it along. From this `Installed/NAME` is made: `f`, `l`, `d` (removed only when empty) and `k` as before. A second install over the
  first adds to the list. Notes that an install which was killed left are made into its list by the next `zine install` or `uninstall`.
- **`ENV:` and other names of two folders.** A script asks whether `ENV:prog` is there, hears yes (`ENVARC:prog`, the folder behind) and writes
  `ENV:prog/x`: the folder is then made in the first one, for every program, as AmigaOS's `ENV:` has a copy of all of `ENVARC:`. A file of
  `ENV:` that only `ENVARC:` has is written, or deleted, in `ENV:` alone: `ENVARC:`'s stays (InstallerLG replaces a file by deleting it; before, a
  program's "Use" also changed what was saved).
- **Shared files.** A file that two installs brought (`k` in the second's list) stays when the first is uninstalled and is the second's from then
  on: its letter in that list becomes `f` or `l`, so the last uninstall takes it away.
- **The menu.** Every new program with a tool icon outside `C:`, `LIBS:`, `DEVS:`, `L:` and `FONTS:`; with none, up to eight new programs under `Work:`.
- **`S:User-Startup`.** The guest reads its `Assign` lines at each start (12.4's promise), after the `assigns` file and never over a name that is
  there already, except `ADD`; a line whose folder is not there is passed over, all other lines are never run, and four places of the table are left
  free for the program. An entry the script wrote or changed between `;BEGIN X` and `;END X` is listed as `s X`, and uninstall takes it out.

### 26.3 An assign nobody made
A program whose text says "make an assign X:" and that ends without a window after `X:` was not found (23.28) gets the window of
section 24 too: "NAME needs the folder X:", with a folder to choose. The choice is kept in the prefix's `assigns` file by `zine assign X: FOLDER`
(new; `zine assign` lists them, `zine assign X: none` takes one out), and the program starts again. The file's folders may be quoted ("...") for a name with
blanks. The kit's file chooser gets a folder mode (`save` 2: its button chooses the folder shown).

### 26.4 Zenith
Archive (`zenith-archive`) gets a button **Install** for an LhA or LZX archive when ZINE is installed: `zine install ARCHIVE` in a terminal
window, where its lines stay to be read; the script's own window comes on its own. The classic desktop's Files has had it since step (d).

### 26.5 Not done
Amiga Shell scripts named Install; a script's `rexx`; AmigaOS's own Shell commands (`Copy`, `MakeDir`) in a script's `run`; `makeassign` outlasting the script
(as on AmigaOS: only `startup` lasts) or reaching the programs it runs; files unpacked by an `lha` that the script runs into a folder that was
there before (not listed); InstallerLG's catalogs. An older Zenix's `zine uninstall` passes over what lies outside its own folders, and `s` lines.

### 26.6 Checks
`tools/zine-guest-test.sh` part i: a script of ours (every kind of write, one outside the prefix refused, a startup entry, a tool icon) run with
NOGUI, its list, the menu, the assign seen by a program, an upgrade, uninstall; without the package as before.

## 27. Settings for Amiga programs (built 2026-12-30)

Approved by the partner ("It must be possible in the settings for programs, to edit assigns and other options.", docs/decisions.md). One
independent design review (12 findings, taken in below; what it cut is in 27.5). A command, `zine set`, does the work; a window in Zenith's
Amiga Programs shows the settings and calls it.

### 27.1 What can be set for one program
| Setting | Values | Where it is kept |
|---|---|---|
| Its assigns | `NAME: FOLDER [FOLDER...]`, up to 12 names | the prefix's file `programs` (27.2) |
| How it starts | in a window as from the Workbench (`-w`), as from the Shell (`-g`), the whole machine (`-t`) | its line in the Amiga menu file, as today |
| Its own screens | in a window, the whole display, as the others | `~/.config/zine/screens` (22.8), as today: by the file's name, so programs of one name share it (the window says so) |
| Its stack | 32 KB to 1 MB; standard: what its icon says, at least 32 KB | `programs` |

For all programs: the common assigns (`zine assign`, which now takes several folders) and the screens' default way.

### 27.2 The file `programs`
In the prefix, text, `#` at a line's start a comment:

    [/home/me/.zine/default/Work/Lister/Lister]
    assign Lister: /home/me/.zine/default/Work/Lister
    stack 65536

A section is one program's file, its path resolved (`zrealpath`); the header goes to the line's last `]`. A folder may stand in double quotes, as
in `assigns`. The guest looks for its section once, at its start: one failed open when there is no file. At most 64 KB is read; a line it does not
know is passed over with a word (an older ZINE meets a newer file).

**Order.** ZINE's own names, the user's Workbench, `assigns`, then `programs`, then `S:User-Startup` (never over a name that is there, 26.2). A program's own
assign **replaces** a common one of its name, but for ZINE's own names (`LIBS:`, `FONTS:`, `C:`, ...) its folders are put **in front** and the standard ones stay
behind: a program that lost `LIBS:` would find nothing. `SYS:` and `PROGDIR:` cannot be set, by `zine set` or `zine assign`. The table of assigns grows from
32 to 48 names, and `PROGDIR:` gets its place before any file is read.

**Programs it starts.** A command or tool that a program starts (`MyApp:bin/tool`) must see the same assigns: the guest names its section in `ZINE_PARENT` when
it has one, and a guest reads that section before its own. The whole machine (`-t`) does not read the file; the window says so.

### 27.3 The command
    zine set PROGRAM                          what is set for it, `NAME VALUE` lines
    zine set PROGRAM assign NAME: FOLDER...   (NAME: none takes it out)
    zine set PROGRAM stack BYTES|none
    zine set PROGRAM screen window|full|none
    zine set PROGRAM start window|shell|machine
PROGRAM is an AmigaOS program's file that is there, else a label of the Amiga menu that one line alone has. It runs in the prefix tool under its lock, writes
beside and renames.
- `start` changes only a line that is just `zine -g|-w|-t PATH` (with files after it: kept); anything else (`cd ... && zine`, `-c`, `-l`) is refused with the reason, as is a
  program with no line, or with several when named by its file.
- **A menu line belongs to its program's path**, not to its exact text, from now on: uninstall and `zine workbench` drop by the path, and an install over an older one
  (or a second run of an installer's script) leaves the line as the user set it.
- The user's menu file is made from `/etc/zdesk/amiga` when there is none yet, as the desktops read one or the other.
- A user's `zine uninstall` takes out the sections of programs that are gone; an upgrade keeps them.
- `screens`: a line is a program's only when its whole name matches (`Show` is not `Show Pics`), in the guest's own writing too; a program named `default` or `key` is refused.

### 27.4 The window
Amiga Programs gets **Settings...** (Ctrl+S) for the chosen program: a window with two pages.
- **This program**: how it starts, its own screens, its stack, and its assigns as a list (name, folders) with Add... (a name, then the folder chooser), Change... and Remove.
- **All programs**: the common assigns the same way, the default for screens, and **Libraries and fonts**: the folders that all Amiga programs share
  (the prefix's `SYS/Libs` and `SYS/Fonts`, in a hidden folder until now; the partner 2026-12-30: "Maybe a shared libs, fonts dir?"): Add file... (`zine add`) and
  Open folder (Zenith's Files there: a library dropped in is found at a program's next start).
A row with several folders shows them all; Change... is off for it (the command line sets several). A change is written at once by the command (one place that writes; what it
refuses is shown in the window's bar) and holds from the program's next start: Amiga Programs reads the menu file again after each. The stack field is taken on Return, when
left, and when the window closes.
Other... in Amiga Programs, which always took the whole machine, asks how: in a window (first) or the whole machine.

### 27.5 Not done
Words after a program's name (`-w` takes them as files, `-g` as arguments: a menu line can be edited by hand); taking out one added library; choosing the Workbench folder in the window (both have commands);
the whole-machine mode's options; a page in the classic desktop.

### 27.6 Checks
`tools/zine-guest-test.sh` part i: each `zine set` and what it refuses, a program that sees its own assign and another that does not, a program started by it that does, a common assign
replaced for one, `LIBS:` put in front, the stack, a line kept over an upgrade, uninstall's clean-up, a damaged file. `tools/zine-desk-test.sh`: the window, an assign
added there and seen by the program.

### 27.7 As built
- `zine set -l LABEL ...` takes a label even when a file has that name; the window uses it for `start`, so two lines of one program can start differently. Two lines with one label: the
  window falls back to the file, and how it starts is off.
- The window is `display/ztools/amiset.c` in `zenith-amiga` (23,380 bytes on the disk, 10,924 before). It keeps nothing: a page is what `zine set` and `zine assign` print. Its message line is always there, so the
  window keeps its size (it filled a 640 x 256 screen exactly, and an error had no room).
- A new assign's name is typed in a field under the list; Add... then opens the folder chooser, for the program's own at the program's folder.
- Files' "Open folder" makes the prefix first (`zp_make`): the shared folders are there before any Amiga program has run.

## 28. What the batches of 2026-12-30 found
- **NodeAmiga programs** (AminetBrowser): the script is joined on after a `HUNK_BREAK` behind the last hunk. LoadSeg stops there; so does ZINE's loader now (d29 6), in both modes.
- **Scalable fonts**: CGTimes, CGTriumvirate and LetterGothic belong to every AmigaOS from 2.04, so programs ask for them without a second thought (AmiSheet ended without a window). ZINE has no
  outline engine: such a name, or a `.font` file with the ID 0x0F03 and no bitmap sizes, is answered with topaz's nearest size and a line that says so. With `FPF_DESIGNED` it is
  refused as before. Checked by `gsmore` (part s).
- **"the desktop refused the window's picture"** was said for a program busy for over 3 seconds after its window grew: the new size was not read yet. It is said only when the refusal
  lasts after ZINE has read the desktop's news.
- **A failed connect** is logged with its address and error when `ZINE_GDEBUG` is set.
- **The desktop screen's pixels on a true-colour desktop**: its BitMap has a depth of 32 and no pixels, and `ReadPixelLine8`, `ReadPixelArray8`, `WritePixelArray8` and their kin took address
  0 for its planes (SmallPlugin2 showed stripes; a write would have hit low memory). A read gives pen 0 now, a write does nothing, as on the desktop with pens. Checked by `gcgx` and
  `gcalls`.
- **The colours a new screen and a new ColorMap have** were a guess past the first four. Measured on AmigaOS 3.1 at every depth: `GetColorMap` gives a fixed table (black, red, green, yellow,
  blue, ... greys at 16-31, then 32 tints of seven brightnesses each), and a screen has the Workbench's four and the pointer's 17-19 on top (`user/zine/defcol.h`, a rule and 16
  numbers). They are what a program without colours of its own shows. The whole-machine mode starts the chips' colours 4-31 so; 0-3 stay the console's. A ColorMap a program makes
  with `GetColorMap` is its own in the window mode too: `GetRGB32`, `SetRGB32CM`, `GetRGB4`, `SetRGB4CM` and `FindColor` answered for it with the desktop's colours. Checked by `gcalls`.
- **A Copper list hung into GfxBase** (PerOneMine4, and the partner's "Should have black bg"): the game opens a screen and then writes the address of its own Copper list, with its
  own colours, into `GfxBase->LOFlist`, which graphics' vertical blank server shows. The whole-machine mode does so now (and shows the screen again when the old address is put back); the window mode says
  that the program needs the whole machine, as for `LoadView`. (A grab that reads the screen's planes and ColorMap, as `wasabi grab` does, shows such a program wrongly on AmigaOS too.)
- **A read over the end of the program's memory** (ColorPicker copies 2,328 bytes from a table of 36): the page behind is shown as empty since 23.47, but a long that begins in the program's own page
  and ends in the next one ended it: a 68040 and a 68060 report such a fault with the address the operand begins at. The page after that one is granted now (`mmu_grant`, `G_STUB`). Checked by `gcalls`.
- **BEAMCON0** (`$DFF1DC`, PAL or NTSC; ComTracker sets it at its start) is among the registers whose writes are dropped in the window mode.
- **exec's DeviceList in the whole-machine mode** was empty, and so was the ResourceList. Blitz Basic 2's keyboard commands walk the DeviceList for `keyboard.device` with no end check (23.26, the window
  mode's), so a game with them hung on a black screen (Blob). The six devices and the CIAs' resources are listed now, `keyboard.device`'s base with room for what that runtime writes there. Checked by `zcalls`.
- **`AutoRequest` and `IntuiTextLength` in the whole-machine mode** (Anoid, Pranger): the first is said in the output and answered with the left choice, as `EasyRequest` is there. Checked by `zcalls`.
- **A window cleared by a blit on a true-colour desktop** was black: ReAction's window.class fills its background with `BltBitMap` and a minterm that clears (0) or sets (`$FF`) whatever the source, the
  pen's planes chosen by the mask (Armada: black behind grey gadgets). On a window's 16- or 32-bit canvas such a blit gives the colours of the pens now. A BitMap of the program's own keeps the plain values. Checked by `gcgx`.
- **A program with a project's icon** (Elements): its icon is of the type project and its default tool is the program itself, so the Workbench starts it with that icon as its first file, and it
  reads its tool types from there alone (without them: "Cannot find Elements data file"). `zine -w PROGRAM` without files does the same for such an icon. Checked by part a (`gproj`).
- **iffparse's hooks and A4** (Magazyn: "Not an ILBM"): a stream hook of its own that reads through its C library, called without setting its small data's register up. It works on AmigaOS since iffparse
  has the caller's A4 there when it calls; ours had its own. The library is built without A4 now. Checked by `gmui38`.
- **The missing file asked for in two cases more** (24): a program that opened a window or a screen and gave up again at once (Impero, without its `Impero.font`): the file was missed after the first
  one came, the program ended by itself within 3 seconds of that, and no key, button, menu or close came for it. And a library that is there but older than the program asks for (MP3-TagED wants
  `popupmenu.library` 9, its archive has 8): the window names the version. Checked by `tools/zine-desk-test.sh`.

## 29. What the batches of 2026-12-30 found, part 2
### 29.1 A window on a BitMap of the program's own (`WFLG_SUPER_BITMAP`)
Puzzler's picture never showed: it opens a GimmeZeroZero window with `WFLG_SUPER_BITMAP` and its own BitMap, which it has filled by hand. The flag was not read; the window had a canvas like any other.
- The inside's RastPort has the program's BitMap now and draws into it, all of it, in the BitMap's own coordinates, seen or not. After each drawing the part that is seen (the layer's `Scroll_X`, `Scroll_Y`
  and size) is copied into the window's canvas (`gx_sbm_show`), and from there everything is as before. AmigaOS keeps only the unseen part up to date in the BitMap; here all of it always is.
- What the runtime draws in the inside itself (gadgets, on the canvas) goes the other way before the next drawing (`gx_gdirty` notes it, `gx_sbm_take` copies it), as on AmigaOS, where the gadgets are in
  the layer. Not on a graphics card's canvas: there a gadget is lost where the program's BitMap is shown again.
- `ScrollLayer` shows another part, `CopySBitMap` what the program wrote in the BitMap itself; `SyncSBitMap` has nothing left to do but the gadgets. `WA_SuperBitMap` implies the flag.
- Without `GIMMEZEROZERO`, which the RKRM asks for with it, the window is an ordinary one that begins with the BitMap's picture (29.26). A program's own layers (`CreateUpfrontLayer`) with a super bitmap are refused as before.

Checked by `gcalls` (part a: `super bitmap` and the four lines after it).
### 29.2 A screen as large as the desktop
TurboBase asks how large the Workbench's screen is and opens a hires screen of that size. On a graphics card's desktop (800 x 600) that is more than the 288 lines an Amiga monitor shows without interlace, so
the window showed the upper left part, every line twice: the program's first requester was cut off. A screen with exactly the desktop's size, larger than its mode shows, is shown whole now, in the desktop's pixels
(`view_of` in `zscreen.c`). Checked by `tools/zine-screen-test.sh` (`gscreen desk`).
### 29.3 The old look's pens, a requester's title, reserved vectors
- **A black screen** (Galaxy mapper): a screen without `SA_Pens` whose DetailPen is 1 and BlockPen 0. The frames were drawn in BlockPen: black on black. Measured on AmigaOS 3.1 for 15 pairs: lines, fills
  and texts are in BlockPen and the texts on a fill in DetailPen (23.59), but with a BlockPen of 0 the two change places, and two equal pens count as DetailPen 0 and BlockPen 1. `dri_Pens[DETAILPEN]` and
  `[BLOCKPEN]` stay as asked. Checked by `gcalls` ("old look's pens").
- **A requester without a title of its own** (`AutoRequest`, an EasyStruct with no `es_Title`) has its window's title, and "System Request" only when there is none, as the autodoc says.
- **The fourth vector of every library** (-24) is reserved and answers 0, as on AmigaOS; it ended the program. Checked by `gcalls` ("reserved vector").
- **A hook that leaves its own A4** (ACSE's timer hook): `CallHookPkt` gives the caller its A4 back. AmigaOS (measured on 3.1 and 3.2.1) keeps no register there: the program works with 3.2.1's window.class and
  crashes the machine with 3.2.3's. Checked by `gcalls` ("a hook's a4").
- **dos.library's old calls answer in D1 as well as D0** (`CFDD`, zcf.i; measured on 3.1 and 3.2.1: Open, Read, Write, Seek, Lock, Input, Output, IoErr, SetIoErr, DeleteFile, CurrentDir, CreateDir,
  SetProtection, DateStamp, LoadSeg, WaitForChar, GetProgramDir; Close and UnLock leave 0). MeetBall reads with the handle Open left in D1. The whole-machine mode too. Checked by `gcalls` ("dos answers in d1").
- **The Workbench's screen is called "Workbench Screen"** in `sc_DefaultTitle` (seen on 3.2 and 3.9): Blitz Basic's FindScreen looks for it by that name (Petro ended by a
  fault). `sc_Title` stays "Zenix desktop". Checked by `gcalls` ("the Workbench's name"), with the whole machine by `zwb`.
- **`OpenIntuition`** (-30) does nothing, as on AmigaOS, where Intuition is open already (MemMon).
- **rexxsyslib's base has its own fields** (struct RxsLib): the five lists (tasks, libraries, clips, messages, programs), empty, and exec's and dos's bases. ClipEdit walks the clip list and showed the
  memory behind a base that was too short. Checked by `gmui38` ("rexxsyslib").
- **The math libraries keep A0, A1 and (where it is not half of a double) D1.** ZINE's destroyed them, as the rules allow; mCAD keeps its view in A1 across `SPSub` and `SPMul` and works on 3.2,
  but here its grid never ended and wrote over the memory. All six libraries, the whole-machine mode too. Checked by `zcalls` (mathffp).

### 29.4 What AmigaOS lets through (2026-12-30)
Three programs of one batch ended here and start on AmigaOS 3.2.

- **A write to the last 4 KB of all addresses is dropped** under memory protection: a pointer of 0 less a few bytes. No Amiga has anything there.
  UltimateSPY ends its arguments with a 0 in front of a NULL buffer, Catalog (a compiled BASIC program) patches a library whose base it reads as 0.
  Not with `MMU=STRICT`. Checked by `gpeek`.
- **From the Workbench a0 points at memory** (8 bytes of nothing, d0 0), not at 0, for startup codes of that kind.
- **Hunks of size 0 that only the header lists** may be missing at the end of the file (Textra 1.16's third): they are allocated, empty. A file that ends
  before a hunk with a size is still refused. Both modes. Checked by `tools/host/zine-test.sh`.
- **`OwnBlitter` starts the look for a takeover** (23.19), as `Disable` does. Turbo Hockey (Blitz Basic) calls no other function before it puts its own handlers
  in the vectors and waits for them: it stood still with no window and no word, now `zine` says it needs the whole machine. Checked by `gcalls take blitter`.

### 29.5 The registers AmigaOS keeps (2026-12-30)
A library call may change D0, D1, A0 and A1, but AmigaOS keeps some of them, and programs live on it: Greed and Turbo Hockey call `WaitPort` and `GetMsg` with
A0 set once. `gregs` calls 75 functions of exec's, graphics', intuition's and utility's and prints what became of the four; its output on AmigaOS 3.1 and 3.2.1 is the same but for one
letter (`tools/tests/zine/gregs.txt`). What AmigaOS keeps, ZINE now keeps in both modes (`CFK`, zcf.i); `WaitPort` also leaves the message in A1. A saved register costs
two moves a call. Checked by `gregs` with `tools/regs_check.py`, in `tools/zine-guest-test.sh` and `tools/zine-emu-test.sh`.

(Greed itself runs from a Shell only: started from the Workbench it reads a list that it makes only there, and ends.)

**A catalog by its whole path** (regedit of the GoldED package: `progdir:catalogs/english/regedit.catalog`): a name with a device in it is
taken as it is, as `AddPart` would join it, and `OC_BuiltInLanguage` 0 means that the program has no English of its own, so a file is read for
English too. AmigaOS 3.2 goes on past the same call. Checked by `gasl` ("catalog path").

ANSIEd's demo works on AmigaOS and not here: it calls dos 28 bytes under its base, a BCPL entry in the middle of a vector, to start a console handler of its own. It says "finddevice failed" in a requester.

### 29.6 A pointer kept in a word (2026-12-31)
VTrainer (Blitz Basic) keeps `AllocMem`'s answer in a 16-bit variable and copies 72 bytes with `CopyMem` to what is left of it: below 32 KB or in the last 32 KB of
all. On an Amiga nothing is there or nobody misses it; here the program ended. `CopyMem` and `CopyMemQuick` in guest mode leave out a copy to such an address when no memory of
the program's is there, said once with `ZINE_GDEBUG`. It costs one compare a call. Checked by `gcalls cut copy`. *Seen*: VTrainer 4.2 shows the picture AmigaOS 3.1 shows.

### 29.7 InitBitMap leaves the plane pointers alone (2026-12-31)
Telekommando calls `InitBitMap` with the BitMap in A1; A0 is on its stack. AmigaOS writes the 8 bytes before the plane pointers and no more (the autodoc: the planes are not
initialized), which lands on arguments nobody needs again. Guest mode cleared all 40 bytes, and so the program's own pointers. It writes the 8 bytes now, as `zine -t` always did.
Checked by `gcalls bitmap's planes kept`.

### 29.8 The flags after a call (2026-12-31)
Sorksemmelvostek calls lowlevel.library's `ElapsedTime` and branches on the condition codes without testing D0. AmigaOS promises nothing about them, but its functions
mostly end with the answer moved to D0. Every stub that calls ZINE's C code now ends with `tst.l d0` (2 bytes each, both modes and the libraries). Checked by
`gcalls flags after a call`.

### 29.9 Programs that take the interrupts, run twice (2026-12-31)
On a machine without protection page 0 is one for all, so a handler that a program put there is still there when the next run begins. A run at the same address then set
the same value, ZINE saw no change (23.19) and the program waited for ever. What page 0 holds of the program's own addresses when it begins is now cleared: nothing of it
has run yet, so it is an earlier run's. Seen once in `gcalls take` followed by `gcalls take blitter` at one address.

### 29.10 ReadArgs as AmigaOS has it (2026-12-31)
Visage's template has 57 items; ZINE took 32, and 32 words of a line. Both are counted now and the room is allocated (both modes). Then Visage thought it had been given files:
a `/M` item that gets nothing is 0 on AmigaOS and was an empty list here. So 110 lines were run on AmigaOS 3.1 and 3.2 (the same answers), and `user/zine/bargs.c` follows them:
- A word that is no keyword goes to the first item that takes one and has none; a `/M` item takes all that reach it (with `/K` too), before and behind its own keyword, in the
  order of the line. A `/A` item after it that got none takes the last of them, but the list keeps one. Two `/M` items: 114.
- `=` ends a word (`PP=u=v` is `u` for PP, then `v`); one without its keyword is 120, as is a quote without its end. `;` ends the line. A quoted word is never a keyword.
- A keyword without its value is 117 (ZINE said 114), a keyword given twice 118 (`/S` may be), `/T` with something else than YES, NO, ON or OFF 117.
- `/N`: digits, perhaps after a `-`, of at most 32 bits; no `+`. `/M/N` is a list of pointers to numbers.
- `/F`: after its keyword the rest of the line as it is, quotes too; else the first word without its quotes and the rest as it is. Blanks at the end go.
- IoErr is left alone when all is well; `CS_CurChr` is behind the line, so that the next call reads the next one.
- `?` alone shows the template (then `RDA_ExtHelp`) and asks for the line, unless `RDAF_NOPROMPT` is set.

Checked by `gcalls long templates and lists` and `arguments as on AmigaOS`. *Seen*: Visage from the Workbench asks for files to view, as on AmigaOS 3.2.

### 29.11 An alert's list without an end (2026-12-31)
QuadraComposer's text for `DisplayAlert` lacks the 0 that ends the list, so what follows in the program is read as more lines, at places outside the box, where an Amiga shows
nothing. The requester ends at the first line outside the box now, and two texts at one height share a line.

### 29.12 Sprite 0 (2026-12-31)
Solar System Wars asks for all eight sprites by number and wants 1 to 7: it stops when it is given 0 too. On AmigaOS sprite 0 is the pointer's, so `GetSprite` refuses it until
the program calls `FreeSprite(0)`; after that the lowest free number comes first (measured on 3.1 and 3.2, the same). Both modes do so now. Checked by `gcalls sprite numbers`.

### 29.13 A window with a Requester stays active (2026-12-31)
A program's Requester is a window of its own on the desktop (23.28), and its focus came while it was being opened, before ZINE had noted whose it was: the program was told that
its window was no longer active (`IDCMP_INACTIVEWINDOW`), which AmigaOS does not say, since the requester is in the window. Solar System Wars then went to the background. It is
known from the start now. Checked by `ggad`.

### 29.14 potgo.resource (2026-12-31)
Solar System Wars also asks `potgo.resource` for the second button's bits. Window mode has it now: `AllocPotBits`, `FreePotBits`, and `WritePotgo`, which does nothing, since the
kernel keeps POTGO as the buttons need it. The mouse port's bits ($0F00) are the system's and never given (measured on 3.1 and 3.2, the same); `zine -t` gave them, and does not
any more. Checked by `gcalls button bits`.

### 29.15 The program's folder by its full name (2026-12-31)
Started as `./Program`, PROGDIR: and the lock of `GetProgramDir` had the name `Zenix:folder/./`, which means nothing on an Amiga: Phone-Price put its own name behind it and did not
find its icon. The folder is its full name from the top now, whichever way the program was started. Checked by `gcalls program dir's name`.

### 29.16 The integer instructions a 68060 lacks (2026-12-31)
A 68060 has no `MULU.L`/`MULS.L` with a 64-bit product, no 64-bit `DIVU.L`/`DIVS.L`, no `MOVEP`, `CMP2`, `CHK2`, `CAS2` and no `CAS` at an odd address (vector 61). A program built
for a 68020 has them, compilers use the first ones to divide by a constant, and AmigaOS's `68060.library` does them. `zine -t` has Motorola's package for it (d29 16.14), but in
window mode such a program was killed. The kernel hands vector 61 to the guest now (`guest_fault`), and `user/zine/g060.c` carries the instruction out on the saved registers, with every
addressing mode (`gx_ea`, which also got the 68020's long forms, for the blitter's writes too). A division by zero and a `CHK2` out of its range go on as the CPU's own exceptions.

Checked by `gint`: 27 forms, each with 100 random operands, the registers, the memory and the defined flags in one sum. It ran on AmigaOS 3.1 and 3.2.1 (68020) for the reference, and
must give the same on the 68030 and the 68060 (part f). The FPU's: 29.17.

### 29.17 The FPU instructions a 68040 and 68060 lack (2026-12-31)
FSIN, logarithms, packed decimal, denormals: AmigaOS's `68040.library` and `68060.library` do them, and in window mode a program that met one was ended. ZINE now loads the kernel's
part with Motorola's package before the guest starts (D105 18), and the guest never notices. Nothing on a 68881, a 68882 or the PiStorm's own FPU, which have them.
Checked by `zfpux` (38 instructions) in `tools/fpu-test.sh` parts `sp40` and `sp60`.

### 29.18 The mouse button without a click, and registers after a call (2026-12-31)
A-Gene, written in GFA-BASIC, waits for the mouse button with `MOUSEK`, which reads `$BFE001` and `$DFF016` itself: left, right and middle. The kernel's question
to a wheel mouse pulls the middle button's pin low for 2 ms a frame, and the program took it for a press. The kernel does not ask while a guest runs any more
(DESIGN D135). Checked by `input-host-test`.

GFA-BASIC also goes on with A0 after `ClearScreen`, which is no promise of AmigaOS. So 26 calls of graphics and intuition were run on AmigaOS 3.1 and 3.2 with known
values in D0, D1, A0 and A1. The same on both, and ZINE keeps at least these: `SetAPen`, `SetBPen`, `SetDrMd`, `Draw`, `WritePixel`, `RectFill`, `ClearEOL` and
`ClearScreen` keep A1; `SetFont` and `TextLength` A0; `Move` and `ReportMouse` all four; `SetSoftStyle` D0 and A1; `ScrollRaster` and `SetRast` D0. (New here: `SetFont`,
`ClearEOL`, `ReportMouse`.) A screen title a program writes into the structure by hand shows at `ShowTitle`, not at `RefreshWindowFrame` (measured on both).
`zine -t` had no `ReportMouse`: it has now. Checked by `gcalls registers after a call`, in both modes.

### 29.19 A lock's name is the volume's (2026-12-31)
`NameFromLock` (and what uses it: `NameFromFH`, `GetCurrentDirName`) gave the longest assign's name, so the program's own folder was `PROGDIR:`. AS-UpDown and
AS-Montana II put `/data/standard.iff` behind it, which then means the folder above, found no picture and stayed empty. AmigaOS never answers with an assign: it is
the volume and the whole way now, `Zenix:games/AS-UpDown`, or `RAM:` for what lies there. Checked by `gcalls program dir's name`.

### 29.20 A window that draws in the screen's buffers, and patterns in colours (2026-12-31)
HelmDemo, a presentation program, buffers its screen (`AllocScreenBuffer`) and puts the buffer it draws in into its window's own RastPort. ZINE counted that as
drawing in the window and showed the window's canvas, still empty, over the finished page: all grey. Drawing through a window's RastPort with another BitMap in it is
no change of the window now; when the BitMap is one of the screen's buffers, the screen is what is shown, and the window's canvas takes the picture before a menu
or another window comes over it. Checked by `gcalls a window on a buffer`.

Its background is a pattern in several colours: an `AreaPtSz` below 0 means one pattern for each plane, one after another (the ROM Kernel Manual, "Multi-Colored
Patterns"). `RectFill`, area fills and `BltPattern` drew the first plane's in all of them. Now right on planar and graphics card BitMaps, and in `fillrectclass`; a
pattern of 256 lines (size 8) no longer counts as one line. Checked by `gcalls pattern in colours` and the card test's scene. The page is AmigaOS 3.2's.

### 29.21 The serial port's speed, and a block used just after it was freed (2026-12-31)
The Roland D-110 editor, a MIDI program, sets the serial port's speed in the chip itself (`SERPER`, `$DFF032`) and was ended for it. The write is dropped now, like
POTGO's: the port is not the guest's, and nothing else of it is touched. Its data register still needs the whole machine.

AMOS's runtime, at its end, frees a big block of its own code and calls into it once more. On an Amiga the code is still there; ZINE had given the block back to
Zenix at once, so the program ended by a fault instead of quietly (Ceporro 2000). The last big fast RAM block freed now stays until memory is asked for or
counted. Chip RAM goes back at once. Checked by `gcalls reads past the end` and `freed in parts` with memory protection on (part m).

### 29.22 Fonts for title screens (2026-12-31)
A game may bring a font of 100 lines for its title. diskfont.library read fonts by the desktop's limits (64 lines, 64 pixels a
letter, 256 KB), which are there for its own memory, and answered "no such font" (Forgotten Empires: "Can't Open Font"). For the guest's own
fonts the limits are 1,024 lines, 1,024 pixels a letter and a 1 MB file; the desktop's stay. Checked by tools/amifont-host-test.c.

### 29.23 GT_ReplyIMsg given something else (2026-12-31)
PhoneWizard, a voice mail program with gtlayout.library, answers its messages with the library's handle instead of the message. AmigaOS lets
that pass; ZINE took a reply port out of the handle and the program ended by a fault. gadtools' `GT_ReplyIMsg` now answers only what is marked as
a message (`NT_MESSAGE`, as every message taken from a port is). Checked by `gcalls` "GT_ReplyIMsg no message".

### 29.24 A font's .font file alone beside the program (2026-12-31)

Loto99's archive has `Dict.font` and the size file `8` loose beside the program, and the program offers to install them: it looks for `FONTS:Dict.font` first.
Since 25.8 that name was found in the program's own folder, so it never offered, its font could not be opened and its buttons' texts were cut. The program's
folder is now one of FONTS:'s only when it holds a whole font, `NAME.font` and the folder `NAME`. **Checks:** `gcalls` ("own Libs and Fonts": a whole font
beside the program); the archive itself, whose question comes as on AmigaOS.

### 29.25 A console window's colours are pens (2026-12-31)

ASimplex writes `CSI 41;32m` and its window was green on red: the numbers went to the terminal as ANSI's. On the Amiga they are pens: on a Workbench
0 is the grey ground, 1 black, 2 white and 3 blue, so ASimplex is white on black. Zenix's terminal is light on dark, so `zcon.library` turns them so:

- **On pen 0**: pen 1 is the window's own text colour, 2 bright white, 3 bright blue.
- **On another ground**: as on the Workbench, light grey, black, bright white and bright blue.
- **Pens 4 to 7** stay ANSI's colours, and a sequence with other colour numbers (38, 48, 90 and up) goes through as it is.

A program run in a shell's own terminal is not changed. **Checks:** `gcon` (part k): pen 2 on the ground and pen 3 on pen 2, in pixels.

### 29.26 More registers, a window's box at once, a super bitmap with borders (2026-12-31)

- **Registers.** CopperPrefs calls `TextFit` in a loop and counts on what it leaves in A0. 26 more calls were measured with `gregs` on AmigaOS 3.1 and
  3.2.1, and those that kept too little here keep it now: `TextFit`, `TextExtent`, `AskSoftStyle`, `SetSoftStyle`, `CloseFont`, `SetABPenDrMd`, `GetAPen`,
  `PolyDraw`, `PrintIText`, `ToUpper`, `ToLower`. Whole-machine mode runs the first 49 calls (`gregs short`): the rest needs what that mode has not.
- **A window's box.** Blitz Basic's `WMove` and `WSize` ask for the move and then look at the window's `LeftEdge` or `Width` until it is there, with no call in
  the loop. Here the desktop's answer came in only at the program's next call, so A_Sweeper stood still for good. `MoveWindow` and `ChangeWindowBox` write
  the new place at once (put right if the desktop chooses another), `SizeWindow` and `ChangeWindowBox` wait for the desktop's new size, 0.3 s at most.
- **`WFLG_SUPER_BITMAP` without `GIMMEZEROZERO`.** MandelMountains writes its "about" text in a BitMap and opens a window with borders on it. The window begins
  with that picture now, its borders on top. It is copied once: such a window is not kept in step with the BitMap afterwards.

**Checks:** `gregs`; `gcalls` "box at once" and "super bitmap, borders" (part a); the three programs.

### 29.27 `CON:` on a window of the program's own (2026-12-31)

VoiceTest opens a window and gives it to `CON:` for its text: `CON:0/0/225/400//NODRAG/NOSIZE/NODEPTH/WINDOW0xB9213F8`. That was refused, so it ended. Now
the console is there: `zcon.library` opens `console.device` on the window (22.9), which draws the text with the Amiga's own sequences and pens, and
takes the window's keys that its IDCMP does not ask for. The lines are edited as in the other consoles (Backspace, Ctrl-X, Return, Ctrl-C...); the
device's answers (the window's bounds, the cursor's place) go to the reader, and a close gadget's raw event ends a cooked read. `Close` closes the window
as well, as AmigaOS does (the Guru Book's `ConWindowC.c`). An address that is no open window is refused. A window the program closed itself ends the reads.

While a program waits in a console read the desktop's events are now taken at every round of the wait. They were taken once a tick by the runtime's own
copy of the clock (23.38), which the kernel writes only when it finds the program running: one asleep in the read got no more of them.

**Checks:** `gcon win` (part k): a line typed and edited, an arrow in raw mode, the window gone after `Close`; VoiceTest.

### 29.28 The blitter of a program that holds the sound channels (2026-12-31)

MineRunner (a game on a screen of its own) takes audio.device's four channels and then draws its figures with the blitter's registers. Its title came without
the logo and the figures. An open of audio.device gives the program the chips' page (22.1), so its writes never came to the runtime's blitter (23.21): they started
the real one, with addresses the runtime had given it in fast RAM. The blitter knows only the chip RAM part of such an address, so the pictures went to
places in chip RAM that were not the program's. Now `OwnBlitter` takes the page back when memory protection is on: Paula's registers are passed on one by one from then on (23.33), as
for a player without audio.device, and the blits are done by the runtime, in the program's own memory. A program that holds the channels and starts the
blitter without `OwnBlitter` is as before. Without memory protection nothing changes.

**Checks:** `gblit a` (parts m and f): the six sums again with the channels held; MineRunner.

### 29.29 A library asked for by a path that is not there (2026-12-31)

The French Audio Gallery opens `libs/diskfont.library`, its own copy, and its archive has none. AmigaOS looks at the name behind the path among the libraries in
memory, where Workbench has put `diskfont.library`, and gives that one. Here the open failed and the program, which does not check, jumped to nowhere. Now
a path with no file behind it gives the runtime's own library of that name, if there is one; a file at the path is still what is loaded when there is one.
Where the runtime has none either nothing is said (until later that day it said its own file was not there; `tools/zine-desk-test.sh` found it).

**Checks:** `ggfx` "library path" (part a); Audio Gallery's title picture.

### 29.30 A public screen by its name before the NewWindow's Screen (2026-12-31)

WBsteroids opens its window with a `NewWindow` whose `Type` is `PUBLICSCREEN` and whose `Screen` field holds 2, and names the screen in `WA_PubScreenName`. AmigaOS
goes by the name. Here the 2 was taken for the screen and the window refused, so the game ended with nothing said. The name goes first now.

**Checks:** `gcalls` "junk screen" (part a); WBsteroids.

### 29.31 A new gadget ends the list, and a hunk with only its HUNK_END (2026-12-31)

ChemicalDB makes its 134 gadgets all with the context gadget as `previous` and then chains them itself. `CreateGadget` here put what `previous` had behind it behind the
new gadget, which left a loop in the program's list, and the drawing never ended: a window without a border or contents. On AmigaOS 3.1 the new gadget ends the list, for every
kind (measured). It does here now, in both modes.

DefaultTool-Changer's header lists four hunks; the file gives three, and for the last, 3,944 bytes, only a `HUNK_END`. AmigaOS starts it; here it was "damaged". A `HUNK_END` with no hunk
before it now stands for a hunk that the header sizes and the file leaves empty, when the file ends without it. A file cut off after a hunk is refused as before.

**Checks:** `gcalls` "new gadget last" (part a); `zine-core-test` (the hunk with only its end, and the cut file); ChemicalDB, DefaultTool-Changer.

### 29.32 A text gadget's label inside it (2026-12-31)

ChemicalDB's row and column names are text gadgets with no text of their own, only a label with `PLACETEXT_IN` and `NG_HIGHLABEL`: AmigaOS draws it in the middle of the gadget, in the
highlight pen. Here a label inside was drawn for buttons alone. Now for text and number gadgets too, and a button's label follows `NG_HIGHLABEL`.

**Checks:** `gcalls` "label inside" (part a); ChemicalDB.

### 29.33 A string gadget's StringExtend, and its text to the right (2026-12-31)

Intra makes `GadTools` string gadgets and then sets the active text's pens in their `StringExtend`, which AmigaOS 3.1 always gives them, behind the `StringInfo`, with pens 1 and 0 (measured). Here
the pointer was null, the pens went to address 6, over exec's base, and the program ended at its next call. The extension is there now, and its pens are used when they are not those two; a
program's own string gadget with one is drawn in its pens as well. `STRINGA_Justification` at `CreateGadget` and the gadget's own `GACT_STRINGRIGHT` and `GACT_STRINGCENTER` place a text that fits. The
extension's font, its edit hook and its work buffer are not used. A disabled one is dotted inside its ridge only, as there.

**Checks:** `gcalls` "string extended", "string has pens" (part a); Intra.

### 29.34 ADKCON written before a program has the sound (2026-12-31)

SonicArranger's demo clears the sound's modulation bits in ADKCON (`$DFF09E`) as the first thing it does with the chips. The write is one of those the kernel does for a program that has the
sound channels (23.33), but before that it ended the program: the list of 22.14 stopped at INTREQ, one register short. It is dropped now like its neighbours.

**Checks:** `gcalls` "reads past the end" (part a); SonicDemo.

### 29.35 An overlaid program that a packer put a hunk before (2026-12-31)

SonicArranger's demo is overlaid and packed: the packer's hunk is the first, so every hunk of the program's lies one entry later in the hunk table than its overlay parts say. Its loader gives
`LoadSeg` the table from the second entry on, and AmigaOS counts from the address it is given. Here only the table's own start was known. Any entry of it does now, in both modes, and
a part must still end inside the table.

**Checks:** `zovl` "a hunk table from its second entry on" (the whole machine: `tools/zine-emu-test.sh`; window mode: `tools/zine-guest-test.sh`); SonicDemo.

### 29.36 The loader by longwords; the Amiga ScummVM plays (2026-12-31)
The loader (`hunk.c`, both modes) cleared each hunk and copied its data a byte at a time, and fetched each relocation through two calls. It clears and copies
longwords now, eight a round, and runs straight over the relocations when they are in memory. Found with a program of ten megabytes (*verified* by the debugger: samples
inside those loops); how much time it saves is not measured. That program, the Amiga ScummVM 1.6.0, plays Beneath a Steel Sky in a window (d140 section 7).

### 29.37 Libraries of the user's own, tried; what a last line may name (2026-12-31)

Thirty-six of Aminet's that had ended for want of a library that is not AmigaOS's were run again with it: req, asyncio, gtlayout, triton, guienv, bgui, popupmenu, wbstart, mtool,
identify, camd, xpkmaster and powerpacker.library and textfield.gadget, each from its own archive. 23 open their windows. Two (Paint and scopemen) need the whole machine, as their last line says, and
play there (d29 16.44). Others show nothing on AmigaOS 3.1 either (PalomaTV, HandBook, AmiAMP, DGM_Player), or want more (`OwnDevUnit.library`, a newer identify.library, a disk).

Two last lines were wrong. HandBook's triton.library asks for its key file `s:triton.key` through `OpenLibrary`, and the window asked the user for that, which `zine add` refuses: only a file
that it takes is named now. And camd.library, which is there but does not start (why was not looked into), was "not found": the line that says it did not start stands alone.

**Checks:** `gneed` (the desktop's test and `tools/zine-guest-test.sh` parts a and i): a key file asked for as a library, and one found at the second try, do not hide the missing one.

### 29.38 The window programs that ended by a fault, once more (2026-12-31)

Of the programs tried in a window, 57 whose last run ended by a fault, and that were not known to do so on AmigaOS, were run on today's build. 14 no longer crash, and three name the whole machine. Of 37 whose
crash the kernel's log names, 24 write the display's or the sound's registers and 4 use memory at a fixed address: for them the whole machine is the place. The others:

- **For the shell:** ybrowse, cogodemo3, CarbonCopy and spell have no icon and read their command line, which a program started as from the Workbench does not have. Started with `zine -g` they
  run. The desktop only makes lines for programs with an icon; the trial had started them wrong. zine's last line names the shell now when a program without an icon ends so under `-w`.
- **InScript** makes a table of as many colours as the desktop has (1 << its depth), which on a desktop of 24 bits is sixteen million. It needs a desktop of at most 256 colours.
- **multi-pred** writes through a null pointer in its code for a desktop of 256 colours. An Amiga does not notice.
- **7plusToGui** shows nothing on AmigaOS 3.1 either. **Audithec** misses a class. **RTTY** has an interrupt of its own that a window program cannot have.

**Checks:** `zine-guest-test` part m ("without an icon").
