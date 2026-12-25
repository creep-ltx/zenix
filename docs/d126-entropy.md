# D126: more sources for the random pool

Approved by the partner 2026-12-23 (the proposal: [d94-render.md](d94-render.md) section 25, item 3). Built 2026-12-24,
branch entropy. The pool itself is D19's ([d19-network.md](d19-network.md) 9.3; [architecture.md](architecture.md)
section 3); this note changes only what earns credit.

## 1. In plain words

A new machine with no seed file waited for about 130 key presses before TLS worked. Now moving the mouse helps too: a
little over two minutes of it fills the pool alone, and keys and mouse add up. Two other sources are mixed in but count
for nothing, because we cannot show that they are worth anything: the CPU's clock against the picture's beam, and the
moments network frames arrive.

## 2. Against whom

The pool's credit answers one question: how many bits must somebody guess who knows everything else? That somebody is on
the network. They know the machine's model, the programs, the time it started to a second or so, and every frame's
timing; they may send frames when they like. They do not see the room, the keyboard or the mouse. Not defended against:
a program on the same machine (without memory protection it can read the pool itself; with protection on it
cannot, and since the audit of 2026-12-24, CON-05, the output's key is no longer taken from the pool at every read
before the first seeding, which was the one way left to follow it), somebody who watches the hand or
the screen with the pointer on it, and a mouse worked by a script (an emulator's, a robot's): its movement is worth what
the script's secret is worth, and the kernel cannot tell a good script from a hand.

The audit's S8 is the kind of mistake to avoid: a value was credited (a byte 0xC0) where only an independent event
deserved it, so 512 bytes in a row "seeded" the pool in 44 ms. Hence three rules here: no credit for a single sample,
only for a stretch of movement that was looked at as a whole; a limit in time, not only per event; and where we cannot
say why a source is unpredictable, no credit, whatever a statistical test says of it.

## 3. The mouse: at most 2 bits a second

**What is unpredictable** is how far a hand moves the mouse from one tick to the next. Not *when*: the counters are read
on the 100 Hz tick, which is the same crystal as the beam (D19's reason for crediting nothing).

**The rule.** The tick puts port 1's counter word in the sample ring when it changed since the last tick, with the
tick's number (7 bits) in place of a credit. Process context rebuilds the movement from it: for each axis a series of
steps, one a tick, zeros where nothing moved. A window earns 16 eighths (2 bits) when all of this holds:

| Condition | Why |
|---|---|
| at least 100 ticks since the last window's end | at most 2 bits a second, however wild the movement |
| at least 32 ticks in which the counters changed | enough to judge; so at most 1/16 bit a tick that moved (the proposal had 1/8) |
| one axis reached 16 counts from end to end | a joystick's switches move a counter by 1 or 2 and back; so does a mouse that lies on an edge |
| on that same axis no lag from 1 to 16 ticks foretold more than 3/4 of the steps | stuck, flipping, steady and repeating counters |
| ... nor did the line through the last two steps | a steady acceleration |

A step counts as foretold when it is within about an eighth of the step before it at that lag (exact for steps up to 3):
a tick that comes late, because interrupts were held off, sees a steady speed a little off. A window that fails is
thrown away: its ticks never count towards the next. Samples are mixed into the pool either way.

**Why a steady speed always fails.** At a speed of v counts a tick the counter shows floor(v(n+1)) - floor(vn). Among
the lags 1 to 16 there is one, q, for which q v is within 1/17 of a whole number (Dirichlet), and at that lag at most 2
steps in 17 differ: 88% foretold, over the 75% allowed. That holds for every speed, whole or not, which is why each axis
is judged alone (two axes together would need lags up to 17 squared) and why the ticks without movement are put back in.

**Why 2 bits a second is defensible.** For a source that a guesser foretells with chance p at each step, the entropy is
at least -log2(p) a step. The rule demands p of at most 3/4 or so against 17 guessers, 0.4 bits a step; the credit takes
2 bits for a window, which is 100 steps when the mouse moves all the time (a twentieth of that) and 32 at the very least
(a sixth). A better guesser than ours exists (a hand is smooth, and a model of it would do better than "as k ticks
ago"); the factor of six to twenty is the room left for it. This is an argument, not a measurement: **no recording of a
real hand on a real Amiga mouse was made** (section 8).

**What earns nothing, and the test that says so** (`tools/random-host-test.sh`): counters that stand (also with no
mouse, or one that is broken); a flip between two places, near or far; random noise on one edge; a joystick held or
waggled at random; 4,000 steady speeds from 0.01 to 127 counts a tick on one axis or both; 1,000 steady speeds seen by
ticks up to 0.5 ms late; 800 patterns that repeat every 1 to 16 ticks; a steady acceleration to and fro; fewer than 32
ticks of movement however long they take. **A pointer moved by software** is no sample at all: `CON_INPUT` (the tests,
wasabid's remote mouse) adds to the movement, not to the counters, and only the counters are looked at
(`tools/input-host-test.c`: 20,000 such records, no sample). Nor does the vertical blank's poll in graphics mode give
one: one sample a tick at most.

**What still earns credit and perhaps should not:** a joystick turned in full circles (its switches then step the
counter like a mouse's; four turns a window; a hand does that too), a broken counter that runs at a steady speed on a
machine whose ticks come much later than the 0.5 ms tested, and any scripted movement that is irregular enough. A
program that writes the counters (`JOYTEST`) needs the chipset, and a program with the chipset has the machine.

**What a listener may see of it:** Zenith Web's external rendering sends the pointer's place on a page to the render
server (sealed unless the seal is turned off). That is a place on the screen a few times a second, after the
acceleration, not the counters at every tick, and it is one more reason for the wide margin.

## 4. Network frames: mixed, credited nothing

`DRV_XFER` with received frames adds a sample of the beam position (`kernel/drv.c`), for every driver. A remote party
decides when frames come and can see them on the wire, and most drivers are polled on the machine's own tick. The sample
costs one chip-bus read a batch, not a frame.

D19's half bit for a SLIP frame's end stays as it was (S8's rules: only netd's port, only after data, once a tick). See
section 8.

## 5. The CPU's clock against the beam: mixed, credited nothing

The beam position is now also mixed in when the ring is emptied (`rnd_work`) and, at the start, 32 times during the hash
of chip RAM. On an accelerator with a crystal of its own those moments drift against the beam; on a stock A1200 (CPU and
beam from one crystal) and in an emulator they do not.

**Why no credit, and no start-up test.** The proposal was a test that measures whether the clocks are locked and then
credits the jitter. We could not show that sound, for three reasons:

1. **Two clocks that drift are not two clocks that are random.** With both rates fixed, every later sample follows from
   the first phase. What is new in each is only the crystals' noise: picoseconds between two samples, against a CPU
   cycle of 20 ns at 50 MHz (an estimate from the usual figures for crystals; not measured here).
2. **No test of the kind that fits here can see the difference.** The host test computes 500 accelerators at 50 MHz +-
   100 ppm that run a loop of chip-bus reads at every tick, *without any noise at all*: each sample is known from the
   two rates and the phase. 254 of the 500 pass the very test of section 3. A test on the machine would have credited
   them.
3. **The real figure needs the real machine**: a long recording on the 1260, a model of its drift, and what is left
   after the model. Neither that nor a second accelerator was at hand, and a figure from an emulator says nothing.

So it is mixed (it can only help, and gives `/dev/urandom` something at the start of an accelerated machine) and counts
for nothing. Emu68's Pi has a real generator (RNG200), which is credited already.

## 6. What it costs

Measured in FS-UAE, a cycle-exact stock A1200 with 4 MB of fast RAM (EMULATOR figures; a test kernel that times 2,000
calls with interrupts off, not kept):

| | before | now |
|---|---|---|
| the tick's look at the ports (level 2 interrupt), the mouse still | 32.1 us | 33.8 us |
| ... the mouse moved (with the sample put in the ring) | 56.0 us | 60.3 us |
| a sample in process context, until the pool is seeded | 0.11 ms | 0.36 ms (about 2.6% of the CPU more while the mouse moves) |
| a driver's batch of received frames | | 26 us more (process context) |
| `rnd_init` at the start | 83.0 ms | 85.7 ms |

So the interrupt costs 1.7 us more a tick (0.02% of the CPU), 4.3 us when the mouse moved; in graphics mode the vertical
blank's poll no longer puts a sample in the ring, which saves about 24 us of a frame with movement.

Once the pool is seeded `rnd_mouse` is not called any more. Sizes: kernel.bin 253,980 -> 254,792 bytes (+812);
`random.o` 3,651 -> 4,363 bytes of code and 272 -> 400 of data. No interface changed: `ZENIX_ABI` stays (5).

## 7. Tests

- `tools/random-host-test.sh`: section 3's no-credit cases, the cap (128 s of the wildest movement: 256 bits, not more),
  a simulated hand in three sizes that does earn credit (a model: it shows that the test lets ordinary movement through,
  not what it is worth), section 5's noiseless accelerators; `tools/input-host-test.c` for what becomes a sample.
- `tools/random-test.sh m` (FS-UAE, the emulated mouse moved from outside, no key touched): 150 s of a few counts to and
  fro and `/dev/random` still waits; moved like a hand, the pool is seeded "by the mouse", not before 128 s of it.
- `tools/browser-host-test.sh`: the status line and the error page name the mouse.

## 8. Not sure, and open

- **A real hand was not recorded.** To do on the real A1200, when somebody sits at it: a minute of ordinary use written
  down tick by tick, then the best guesser we can write against it. If it leaves less than 1/50 bit a step, the credit
  must go down.
- **D19's SLIP credit** (half a bit a frame) rests on the far machine's clock being independent, which is section 5's
  argument in a weaker place: what is unpredictable there is the far machine's software timing, not its crystal, and a
  remote party has a hand in it. By this note's own rules it would get nothing. Not changed here (it was not in what was
  approved, and a machine with only a serial line would wait longer); proposed to the partner.
- **The floppy's index pulse** (one bit) is a motor's jitter and stands on better ground, but was never measured either.
