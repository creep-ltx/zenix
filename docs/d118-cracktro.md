# D118: the cracktro in Zenith web: sound without gaps, frames faster (design note, built)

Status: *built* on branch d118-cracktro (2026-12-20). Measured on the partner's A1200 (PiStorm32-lite + CM4, Emu68,
release 2026122005 with the FPU build `/usr/lib/fpu/zenith-web-js`; test builds run from /tmp only, nothing installed)
and in FS-UAE. **PiStorm figures are Emu68's JIT, not a real 68k's speed; FS-UAE figures are an emulator's.**

## 1. In plain words

The partner's cracktro (bytebandit.xyz: a 320 x 256 canvas drawn by its own JavaScript, a ProTracker player in
JavaScript feeding a ScriptProcessorNode at 11 kHz) played with a short silence every 2.4 s and showed about one frame
in two seconds on the PiStorm. Three things were wrong, in this order of harm:

1. **The browser waited for the sound server.** zenith-web-js worked out from the clock how much sndd would take
   ("two halves ahead of what has played"), but sndd takes only the rest of the half it is filling and nothing more
   until the half playing ends. Every write that reached further was held by sndd, and the whole browser stood in
   `snd_write` with it, up to a half (800 ms): 1.4 to 3.2 s of every 10 s on the PiStorm, mixer and pictures stopped.
   After every real gap sndd also moved its halves by one, so the clock's picture of them drifted a whole half.
   That is the regular gap (the browser's -v log said "the page was late: ~170 ms" twice every 5 s).
2. **A frame's script could outlast the sound.** The sound was rendered only between frames; a frame longer than
   sndd's two halves (1.6 s at most) always left a gap, and on a 68020 a frame takes seconds.
3. **QuickJS was slow at what the page does most**: small arrays destructured (`const [r, g, b] = table[i]`, 960
   times a frame), `Math.round/min/max` calls, `k++` and `s += 2` on `let` variables, `px[i] = c`.

## 2. What was built

**sndd tells the client where it is** (user/sndd.c, user/sndproto.h; docs/d40-sound.md 5). `SND_INFO` with a stream's
handle answers, when asked for 48 bytes (`SNDINFO_D118`), the frames the stream takes now without holding the write
(`room`), the frames taken and not yet played (`ahead`), a half's frames (`half`) and the stream's own gaps (`late`).
An older client asking 32 bytes gets the 32 it always got. zaudio.c (ports/netsurf/zenix) uses it and never waits;
with an older sndd it keeps the clock's guess, now in whole halves and set right whenever a write did wait (it
returns as a half starts: the media player's way, D78 12.1).

**A ring of rendered sound, fed from the scripts' interrupt** (zwebaudio.c, zjs.c). The page's sound goes into a ring
(2 s, 44 KB at 11 kHz; doubled up to 8 s while the page's frames are long); the ring is emptied into sndd whenever it
takes more: at the 20 ms tick, and while any script runs, from QuickJS's interrupt (at most every 30 ms; plain C,
never the page's JavaScript, so a script's run is not broken into). QuickJS's polls between two interrupts
(`zqjs_interrupt_polls`, patch 0040) are kept by zjs.c to about one interrupt every 10-40 ms: its fixed 10,000 polls
were seconds of script on a 68020 (one interrupt in 10 s). A frame whose script takes longer than sndd's halves no
longer empties the stream: the ring plays on under it. The tick comes again at once while the ring has room for a
pull, so the sound gets ahead whenever the machine has time (the window's events still come between jobs).

**The sound first, measured** (zwebaudio.c `behind`, runtime.js, Zenix patch 0040). requestAnimationFrame waits while
what is rendered and not yet heard (ring + sndd) is less than one and a half of the longest recent time the window
spent between two ticks (a frame's time, from one tick's end to the next one's start, forgotten over half a minute;
at least 400 ms, at most three quarters of the ring). It waited at most 2 s before (patch 0030), shorter than one
68020 frame; now it waits as long as the sound gains, and lets a picture through when 2 s of waiting gained nothing
(a mixer too slow for the machine even with all of it still shows the page moving). The front end's answer is how
long to wait before asking again (100 ms to 1 s: half of what the sound still needs); a question every 100 ms took a
good part of a 68020. The samples are made bytes from
the float's bits by a 896-byte table (the exponents 120-126 and the mantissa's top 7 bits; no soft-float compare and
multiply a sample on a 68020): 0.2 % of all floats come out one step apart from `(signed char)(v * 127.0f)`, none
more (all 2^32 floats compared, every 7th, on the PC).

**QuickJS** (Zenix patch 0040, `ports/netsurf/patches/0040-cracktro-speed.patch`; QuickJS-ng 0.17):
- for-of and array destructuring over a plain array walk it by index, with no Array Iterator object and no `next()`
  call a step, when nothing a script can see differs (Array.prototype's own values(), the built-in
  %ArrayIteratorPrototype%.next, no `return` anywhere on its chain);
- `Math.round/floor/sin/pow/min/max...` with number arguments are called without the interpreter's frames;
- `k++`, `k--`, `k += 2` on a `let` become `inc_loc`/`dec_loc`/`add_loc` (which now check the variable is
  initialized themselves), `x = e;` on a `let` loses its `dup ... drop`;
- `obj[key] = val`'s nine-op prelude is one op (`to_propkey_obj`) and its second key conversion is left to
  `put_array_el`'s slow path (the only case it mattered: an undefined or null obj, where it converts before it
  throws, as before); a float key that is an index stays a number (the array's fast path takes it);
- the bytecode cache is named `-z40` (a new opcode: an older build never reads this one's bytecode).
Checked on the PC (tools/browser-host-test.sh, `tools/host/qjs-run.c` under the sanitizers): tools/tests/browser/
qjs-fast.js gives QuickJS's results from before the patch, which are node's but for two lines QuickJS already differed
in (the file says which).

**Smaller**: zpool.c caches the last slabs found by page (a script's short-lived objects looked their slab up three to
five times each in a binary search); ZWEB_ANIMLOG says each scheduler job's time by callback and the cycle
collector's runs; the -v audio line says the writes that waited, the feeds from scripts and the sound ahead.

## 3. Measured

**Where a frame went, PiStorm, FPU build, before** (the page's own timings by wrapping its functions, a copy of the
page in /tmp; Emu68's figures): `draw()` 285-353 ms (drawLines 94-101 ms: 960 colour calls; drawMirror 66-97,
drawLogo 67-69, drawScroller 34-43, drawPage 7-28, drawStars 8); the mixer 69-116 ms for 2,048 frames (the tune's
busy parts cost more), that is 37-62 % of the machine at 11,015 Hz; the picture's upload 7-8 ms; the cycle collector
4 runs in 5 s, 20 ms. With the sound: 4-5 frames in 11 s, and the browser held in `snd_write` 1.4-3.2 s of every 10 s
(writes of 1,102-2,048 frames held 30-330 ms each).

**Micro-benchmarks, PiStorm, FPU build** (microseconds a loop step, before -> after): destructuring a 3-array
15.5-19.2 -> 6.4; `Math.round` 4.3 -> 3.8; `Math.max(0, Math.min(15, x))` 5.6 -> 5.3. Interpreted bytecodes (QuickJS
on the PC counting them, the cracktro's frame and mixer): the frame 36.1 -> 30.9 million (-15 %), the mixer 12.0 ->
9.8 million (-19 %).

**After, PiStorm, the cracktro** (the installed, older sndd there: the client's clock guess in whole halves, not
sndd's answer; the page's own timings): `draw()` 261-324 ms (drawLines 78-86), the mixer 59-108 ms; 13-22 frames in
10 s (1.3-2.2 a second, the tune's busy parts the slower; before: 0.4-0.5), no write held by sndd (before: 1.4-3.2 s
of every 10 s), 74-91 feeds from scripts in 10 s, 2.6-3.6 s of sound ahead; sndd's gap count 6-8 in the 40 s from
30 s to 70 s after the start (before: about 20 in 50 s, and longer ones). Those are the clock guess's: the old sndd
cannot say where it is (a test sndd cannot run beside the installed one: Paula is claimed only by the service
manager's sndd), so sndd's answer was measured in FS-UAE. A before/after picture (two grabs 10 s apart each, the
scroller's progress): see the report of the branch.

**PiStorm, frames longer than sndd's halves** (tools/tests/browser/animaudio.html with each frame spinning 2.5 s of
script, the old sndd): sndd's gap count 7 -> 7 from 30 s to 70 s: none, with 49-50 feeds from scripts in 10 s and
5.8 s of sound ahead (the ring at 8 s). Before D118 such a frame always broke the sound (1.6 s at most in sndd).

**FS-UAE, 68020** (tools/browser-anim-test.sh with the new sndd, fast mode: an emulator's figures). sndd's answer
works: no write held in any figure (before D118 the browser waited in every second write). The Web Audio path itself
is the 68020's limit: for a ScriptProcessorNode that only copies a ready table, QuickJS's call costs ~30 us and the
float-to-byte pass ~20 us a frame of sound (the pass was ~50 us with soft-float compares and a multiply, ~40 us with
`memcpy` and `mulu.l` that gcc put back in), so 11,015 Hz needs more than half the machine; with frames of 2-4 s (the
canvas's own redraw 0.7 s of it) the pump renders 8-10 thousand frames a second against 11,015 and the sound breaks:
24 gaps in 170 s with 2.5 s of spinning a frame, 30 with none (10 and 25 frames drawn in 200 s). QuickJS's interrupt
came once in 10 s there with its 10,000 polls; kept at 156 polls it comes every ~0.35 s and the ring is fed 3-6 times
in 10 s. So the test holds the gap count only with GAPS=1 (a faster machine), and says it otherwise. A 68040 machine
in FS-UAE stalled after opening the sound in one run (not seen on the PiStorm, which is 040-class; open).

**The ceiling.** On the PiStorm this page's script is the limit: about 0.3 s a frame of interpreted JavaScript
(QuickJS has no JIT; each bytecode costs ~0.2-0.3 us there, mostly Emu68's indirect jump between handlers) plus a
mixer that needs a third to a half of the machine. About 2 frames a second with the sound whole is what this
interpreter gives; more needs fewer bytecodes a frame (the page) or a compiler. On a stock 68020 the same page takes
seconds a frame and its JavaScript tracker cannot render 11 kHz even with all the machine: sound and pictures both
break there; a page whose sound is cheap keeps it whole (the test).

## 4. Tests

- tools/browser-anim-test.sh (FS-UAE, 68020, 8 MB fast + 16 MB Zorro III, fast mode, with this branch's sndd):
  tools/tests/browser/animaudio.html (frames made of what the cracktro's scripts do, each also spinning BUSY = 2.5 s:
  longer than sndd's two halves; a cheap ScriptProcessorNode sound) for 200 s: the first frame's checksum is node's,
  at least FLOOR (5) frames drawn, no write held over 80 ms; sndd's gap count from 30 s on and the page's late sound
  are said, and held with GAPS=1 (section 3: the 68020 cannot keep the sound).
- tools/browser-host-test.sh: QuickJS alone (qjs-run) on qjs-fast.js against qjs-fast.expect; the sound-first pages
  as before (soundfirst.html with the sound behind: frames wait).

## 5. Frozen and claimed

`struct sndinfo` grown at its end to `SNDINFO_D118` 48 (`room`, `ahead`, `half`, `late`; docs/frozen-interfaces.md,
docs/claims.md); Zenix patch 0040.
