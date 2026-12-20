# D78: Zenith Player (`zenith-player`) and the ZMV video format

Revision 1, 2026-12-16, branch `d78-video`: the design (sections 1-9) before the code; what was built and measured
follows in section 10. The partner's order: docs/decisions.md 2026-12-16 "Players and the browser before the BBS kit"
(the video/audio player first) and 2026-12-14 "Media player and music player". The brief (the main session's): a
media player that will later include YouTube, converted on the partner's NAS as AmiTube does for AmigaOS; this step
is (1) a video format a 68020/030 decodes cheaply, (2) a PC converter `tools/zmconv`, (3) the player for local files
and `http://` streams of that format plus the sound files Zenix already reads, (4) the NAS service described, not
built. D70 11.6 named the player `zenith-play`; the brief names the package `zenith-player`, which this note follows
(the D70 table's line is updated with it).

## 1. In plain words

- **A video format of our own, `.zmv`**, made on the PC (or later the NAS) from any video by `zmconv`: small
  pictures (160 x 90 or 320 x 180), 256 colours chosen for each few seconds of film, compressed in 4 x 4 blocks the
  way early-1990s PC video was (Microsoft's Video 1, Apple's Road Pizza), and the sound as 4-bit ADPCM or plain 8-bit
  bytes. Decoding a block is a handful of instructions and a table look-up; no multiplications, no FPU.
- **Zenith Player** plays it in a window (or the whole screen, the picture doubled), with play/pause, a seek bar, the
  time, the volume and configurable keys. It also plays WAV, 8SVX and AIFF through the decoder `play` uses. It plays
  a `.zmv` from an `http://` address while it downloads, so a NAS that converts YouTube only has to serve files.
- **The sound is the clock.** When the machine cannot keep up, pictures are skipped, never the sound.

## 2. What exists and is reused (read from the code)

| What | Where | Use |
|---|---|---|
| The sound server and its PCM streams (8-bit signed, 1-2 channels, a double buffer of halves in chip RAM) | `user/sndd.c`, `sndproto.h`, `sndlib.c`, D40 5-6 | the player's sound: one PCM stream |
| WAV, 8SVX, AIFF reader | `user/snddec.c` (D40 9) | sound files, unchanged, built again for the kit (`-ffixed-a5`) |
| The HTTP core (URL, GET with `Range`, response parser, chunked bodies) | `net/http/http.c` (D22 7.4) | streaming; no second HTTP client |
| The connect helper with the one time limit | `zconnect_begin`/`zconnect_end` (libz, exported by libzt) | the stream's socket, made without freezing the window |
| The kit, keys files, the theme | `display/zt/`, `display/lib/keys.c` (D72) | the window, buttons, sliders, keys |
| The deep screen: XRGB in fast RAM, damage pushed to the card | `display/server/deep.c`, D70 4.3 | the frames' pixels land here |
| `DPY_CANVAS` (D57 12.5): a client's planar canvas shown by the server from the client's memory | `displayd.c` | the model for this note's `DPY_PIXELS` |

## 3. Choosing the format (the measurements and the reasons)

**What a 68k can decode.** H.264, MPEG-4 and VP9 need motion compensation, transforms and entropy decoding per pixel:
MintVID reaches about 7 fps of small MPEG on a 68060 (its readme), and AmiTube offers MPEG-1 only "for 68060 and
up". AmiTube's light formats are CDXL (uncompressed frames, 32 colours for OCS, 256 for AGA/RTG, plus a "CDXL+" for
030s) - no decoding at all, but every frame whole: 320 x 180 at 8 bits is 57.6 KB a frame, 720 KB a second at 12.5
fps, too much for a PCMCIA or PLIP network and for a floppy-sized disk.

**The middle road: vector-free block coding of an 8-bit picture.** Each 4 x 4 block of a frame is one of: kept from
the last frame (SKIP), one colour (FILL), two colours and a 16-bit mask (TWO), two colours for each 2 x 2 quarter and
the mask (QUAD), or 16 raw bytes (RAW). This is the family of Microsoft Video 1 (CRAM) and Apple's Road Pizza: its
decoder touches each output byte once, writes long words, and its worst block costs under 40 instructions. The
choice per block is made on the PC by the error against the wanted picture, so a quality setting trades size for
detail. Measured on the PC (section 12.2) on generated test films: 4-8 times smaller than CDXL on moving pictures,
20-100 times on still ones.

**The estimate that decided it** (68020 timings, read from the knowledge base's cycle notes; the 030 is close and its
data cache helps the look-up table): a TWO block is 4 rows of (extract a nibble, look up a long, `and`, `eor`, write a
long): about 6 instructions a row, 30 a block with the operand fetches, 150-200 cycles; FILL 4 long writes; RAW 4 long
copies; SKIP nothing. A 320 x 180 frame is 3,600 blocks: all-TWO about 0.6 M cycles (43 ms on a 14 MHz 020, 12 ms on
a 50 MHz 030); a typical frame with half its blocks kept costs half. 160 x 90 is a quarter. Measured in section 12.3.

**Why 8-bit palettised and not RGB565.** A 16-bit frame doubles every byte decoded, kept and pushed; the deep screen
takes a palette look-up for free (one long read per pixel instead of building XRGB from 565). Dithering is done once,
on the PC, with an ordered (Bayer) pattern that does not move between frames, so a still region stays SKIP.

**Why ADPCM and plain bytes.** Paula plays 8-bit samples; sndd takes 8-bit signed bytes. PCM8 costs nothing to decode
(22 KB/s mono at 22,050 Hz). IMA ADPCM halves that (11 KB/s) for about 20 instructions a sample (a 14 MHz 020 spends
about 3 % on 11 kHz mono, 12 % on 22 kHz stereo). The converter chooses ADPCM by default for streams.

## 4. The ZMV format (version 1; frozen once merged)

All numbers big-endian. A file is a header, a keyframe index, then packets. Unknown packet tags are skipped (a later
version adds packets, never changes these).

### 4.1 Header (64 bytes, at offset 0)

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `ZMV1` (0x5A4D5631) |
| 4 | 2 | header size (64; a reader takes 64 and skips the rest) |
| 6 | 2 | version (1) |
| 8 | 2 | width in pixels (4-1024) |
| 10 | 2 | height in pixels (4-768) |
| 12 | 2 | frame rate's numerator (1-65535) |
| 14 | 2 | frame rate's denominator (1-65535); the rate between 1 and 60 frames a second |
| 16 | 4 | frames (at most 2^24) |
| 20 | 4 | audio sample rate in Hz (0: no sound; else 4,000-48,000) |
| 24 | 1 | audio channels (1 or 2; 0 without sound) |
| 25 | 1 | audio codec: 0 none, 1 PCM8 (signed bytes), 2 IMA ADPCM (4 bits) |
| 26 | 2 | flags (none defined in version 1: 0) |
| 28 | 4 | the keyframe interval the converter used (frames; for information) |
| 32 | 4 | index entries (0-65536) |
| 36 | 4 | the index's offset (64 when there is one) |
| 40 | 4 | the first packet's offset (at most 64 + 8 x 65,536 + 65,536) |
| 44 | 4 | the file's size (0: unknown) |
| 48 | 4 | the largest packet's data in bytes (a reader's buffer; at most 1 MB) |
| 52 | 4 | average bytes a second (for information: the player's buffer) |
| 56 | 8 | zero |

The picture is coded in 4 x 4 blocks: `bw = ceil(width / 4)` blocks across, `bh = ceil(height / 4)` down; a decoder's
frame is `bw * 4` bytes a row and `bh * 4` rows, of which the top left `width x height` is shown.

### 4.2 Keyframe index (at the index offset)

`entries` x 8 bytes: the frame number (ascending) and the file offset of the first packet of that keyframe's group
(its `PAL ` packet). The player seeks with it (a local file: `lseek`; a stream: an HTTP `Range` request).

### 4.3 Packets

Each packet is a tag (4 ASCII bytes), its data's length (4 bytes, at most the header's largest packet), the data, and
a pad byte when the length is odd (packets start on even offsets).

| Tag | Data |
|---|---|
| `PAL ` | first index (2), count (2, 1-256, first + count <= 256), then count x R, G, B bytes |
| `AUD ` | the first sample frame's number (4), the sample frames (4), then the samples: PCM8 `frames x channels` signed bytes (left, right interleaved); ADPCM per channel a state (predictor, 2 bytes signed; step index, 1 byte, 0-88; one zero byte), then `ceil(frames x channels / 2)` bytes of codes, the first in the high nibble, channels interleaved per sample frame |
| `VID ` | the frame number (4), flags (2: bit 0 a keyframe), zero (2), then the block codes (4.4) |
| `END ` | empty: the last packet |

Order: each keyframe's group starts with a `PAL ` packet (a keyframe resets the palette to the packet's colours, the
rest black). Before each `VID ` packet come the `AUD ` packets that start before the next frame's time, so a reader
that has frame N has the sound up to frame N + 1. Frames are numbered 0, 1, ... with no gaps; sound frames from 0.

### 4.4 Block codes

A frame's codes cover every block in raster order (left to right, top to bottom) exactly once. One code byte, then
its blocks' bytes:

| Code | Name | Blocks | Bytes per block after the code |
|---|---|---|---|
| 0x00-0x3F | SKIP | n + 1 (1-64) kept as they are | 0 (never in a keyframe) |
| 0x40-0x7F | FILL | n + 1 (1-64) filled with one colour | one colour for all of them |
| 0x80-0x9F | TWO | n + 1 (1-32) | mask (2), c0, c1: pixel i (row-major, bit 15 the top left) is c1 when its bit is set |
| 0xA0-0xBF | QUAD | n + 1 (1-32) | mask (2) as TWO, then c0, c1 for the top-left, top-right, bottom-left and bottom-right 2 x 2 quarters |
| 0xC0-0xDF | RAW | n + 1 (1-32) | 16 bytes, row by row |
| 0xE0-0xFF | SOLO | n + 1 (1-32) | one colour each (a FILL each) |

A decoder refuses (keeping what it drew, waiting for the next keyframe) a frame whose codes run past the last block,
leave blocks uncovered, or need more bytes than the packet has. A keyframe with a SKIP is refused.

**Decoding a row of a TWO block:** `c0x4` and `c1x4` are the colour repeated in a long; the row's 4 mask bits pick a
long `e` from a 16-entry table (0x00 or 0xFF per byte); the row is `c0x4 ^ ((c0x4 ^ c1x4) & e)`. QUAD is the same
with the longs `c0L c0L c0R c0R`, built for rows 0-1 and 2-3.

## 5. The player's display path: `DPY_PIXELS` (displayd-zenith only)

(D113: the request grew a 32-bit format, a drawn size and a clip for a browser's canvas frames, and is answered on a
chip screen too, through the blitter: docs/d111-canvas-frames.md section 4.)

A frame must reach the deep screen with one pass over its pixels. Today a program's pixels reach Zenith's server only
as `IMG_ARGB` images: a frame would be converted to ARGB by the program (4 bytes a pixel written), copied into a new
image by the server (4 more), blended into the deep screen (read 4, write 4) and freed: three copies of a 4-byte
picture for every frame, against the image budget. The display server already shows a client's memory directly for
AmigaOS windows (`DPY_CANVAS`, D57 12.5); the same shape for an 8-bit chunky picture with a palette:

```
#define DPY_PIXELS 52   /* (D78, displayd-zenith; the base build: -ENOSYS) a[0] the window, a[1] struct dpypixels *
                         * -> 0, -ENOENT, -EINVAL, -EFAULT, -E2BIG */
struct dpypixels {
    unsigned short size;     /* DPYPIXELS_FIRST (32) or more */
    unsigned char format;    /* PIXF_PAL8 1: a byte a pixel, the colour pal[byte] */
    unsigned char scale;     /* 1-4: each pixel drawn scale x scale */
    unsigned data;           /* the rectangle's first pixel (the client's memory) */
    unsigned pal;            /* 256 longs 0x00RRGGBB (the client's memory) */
    unsigned short bpr;      /* bytes from a row to the next */
    unsigned short w, h;     /* the rectangle's size in source pixels (w * h at most DPYPIX_MAX, 1,048,576) */
    short dx, dy;            /* its top left in the window's inside (drawn w * scale x h * scale) */
    unsigned short pad[3];
};
#define DPYCAP_PIXELS 16    /* in struct dpycaps: the server takes DPY_PIXELS */
```

- The server checks the window is the caller's, reads the rows and the palette in place (`sys_peer` checks, as
  `DPY_CANVAS`), draws into the visible parts and the kept copy as `O_RIMAGE` does (`each()`), the window's clip not
  used (as `DPY_CANVAS`), and marks the damage; the card gets it at the end of the pass (`dp_put`, with the 8-bit
  card's dither as for everything else). The conversion is `deep.c`'s new `dp_chunky8` (scale 1 and 2 with their own
  loops), host-tested with the rest of deep.c.
- An older or the base server answers an unknown request; the player then shows the frame as an `IMG_ARGB` image
  (the slow way, said once with `-v`). Not on the chipset: Zenith does not run there (D70 2).
- libdisplay gets `dpy_pixels()`; libzt exports it (appended; no layout of an exported struct changes).

## 6. The program

```
zenith-player [-v] [-f] [-x] [-at X Y] [-size W H] [FILE | URL]      zenith-player -K      zenith-player -B FILE
```

- **Files:** `display/zplayer/zplayer.c` (the window, the loop, the clock, sound), `display/zplayer/zpsrc.c` (the
  byte source: a file or an HTTP stream, a buffer, packets), the format in `user/zmv.c`/`zmv.h` (no system calls:
  the PC's tests build it as it is) and the block decoder's hot loop in `user/zmv68k.S`. The package `zenith-player`
  (depends on `zenith`): `/bin/zenith-player`, the launcher's `player.app`, the manual page.
- **The window:** the picture on a black canvas (centred, at 1x or 2x: `x` toggles, automatic when it fits), below it
  a bar: Play/Pause, the seek slider, the time (`1:23 / 4:56`), a volume slider, Full. A sound file shows its name,
  format and rate instead of a picture. Fullscreen (`f`, `-f`) opens a frameless `WK_OVERLAY` window over the whole
  screen with the picture at the largest whole scale that fits (at most 4); any click or Esc returns.
- **Keys** (`~/.config/zenith-player/keys`, `zenith-player -K` prints them): `play-pause` (Space, p), `seek-back` /
  `seek-forward` (Left/Right: 5 s; Shift: 30 s), `volume-up` / `volume-down` (Up/Down, +, -), `mute` (m), `full`
  (f, Return), `double` (x), `open` (o: the kit's file chooser), `help` (?, Help, F1), `quit` (q, Ctrl-C), `cancel`
  (Esc: leaves fullscreen).
- **The loop** (one process, nothing in the background): wait on the display's port, the stream's socket and the
  next due time together (`sys_evwait`); then in order: (1) sound written while sndd's ring has room (section 7), (2)
  the source read and its packets taken (sound decoded into a sound queue of about 1 s, video packets queued
  compressed, up to 64 frames or 192 KB), (3) the frame whose time has come decoded and shown, (4) the kit's events
  and drawing.
- **`-B FILE`** decodes every frame without a window or sound and prints the time per frame and a checksum of every
  decoded frame (the tests compare it with the PC's decoder; section 9).

## 7. Time: the sound is the clock

- The sound plays through one sndd PCM stream (`snd_open` at the file's rate, `SNDF_STEREO` for two channels, halves
  of 320 ms: the time a picture takes to show must fit between two halves, 12.1; 28 KB of chip RAM at 22 kHz stereo).
  Paula's clock and the E-clock come from one crystal, so the sound's position is the E-clock time since the stream's
  first sample was written (`sys_hrtime`) times sndd's real rate over the file's, plus the position the stream started
  at. (Designed: less a half for each underrun sndd counts; as built not: the count cannot tell a gap of silence from
  a late sndd, and moving the clock by it starved the stream further. A clock more than a half past the written sound
  is set back to it instead: 12.1.)
- **Writes on sndd's beat:** whole halves, each written a few ms after a half ends, so `snd_write` finds room at once
  and the window stays live (12.1).
- **Pictures follow the sound:** frame N is due at N / fps. A frame due now or earlier is decoded; it is shown only if
  it is not more than one frame late; a later one is decoded and not shown (dropped; its blocks are needed by the
  next frame). More than a second behind with a keyframe among the queued frames: the frames before it are skipped
  undecoded. The counts (shown, dropped, skipped) are printed at the end with `-v`.
- **Without sound** (a silent `.zmv`) the E-clock alone is the clock.
- **Pause** closes the sound stream (sndd stops the channels at once: a PCM stream has no pause, D40 5) and keeps
  the position; **play** opens it again. **Seek** goes to the keyframe at or before the time asked, drops the queues
  and opens the sound again there (the sound starts at that keyframe's time: the index's packet offset is the start
  of its group, whose sound starts with it).
- **Sound files** (WAV, 8SVX, AIFF) play through `snddec.c` (`sdec_read` into the same sound queue); seeking
  re-opens the file and reads to the place (snddec reads in order; a file sits in RAM or on a disk, the cost is a
  read).

## 8. HTTP streams

- `zenith-player http://HOST[:PORT]/PATH` connects with `zconnect_begin` (the one time limit), sends a GET (the HTTP
  core's request), and reads the answer as it comes, the socket waited on together with the window. The bytes go to
  a buffer of 256 KB (a file: 128 KB; smaller down to 64 KB when memory is short; grown to the index and the
  largest packet when the header asks for more); playing starts
  when 2 s of it are buffered (the header's rate) or the stream ended. A stall (the buffer empty) pauses the clock,
  says "Buffering" in the bar, and goes on when 1 s is there again.
- **Seek in a stream:** a new GET with `Range: bytes=OFFSET-` from the index (the core's resume request). A server
  that answers 200 instead (no ranges) cannot seek: the bar says so, the stream goes on. The NAS service (section 9)
  serves files with a server that knows ranges.
- `https://`: not in this step (the TLS helper adds 30-50 KB/s of work on a 68030; a NAS on the home network serves
  `http://`). Redirects are followed (at most 3, never https to http: the core's rules).
- Everything from the network is untrusted: the header's numbers are range-checked (4.1), a packet longer than the
  header's largest or 1 MB is refused, a frame's codes are checked as 4.4 says, the index's offsets must grow and lie
  inside the file.

## 9. The NAS service (described, not built in this step)

A small container on the partner's Synology (Docker, managed in Portainer): Python's standard library HTTP server (or
nginx in front for ranges), `yt-dlp`, `ffmpeg` and `zmconv` (copied from this repository's `tools/zmconv`). Endpoints:

- `GET /search?q=WORDS` -> a plain-text list (one result a line: `ID<TAB>DURATION<TAB>TITLE`), from `yt-dlp
  "ytsearch20:WORDS" --flat-playlist --print`. Text, not JSON, so a 68k reads it with no parser.
- `GET /video/ID.zmv?preset=small|medium|large` -> converts on the first request (yt-dlp downloads at most 480p,
  zmconv makes the preset) and serves the file with `Content-Length` and `Range`. While converting, the file is
  served as it grows (zmconv writes the header and index last-known as zero entries: the player treats a missing
  index as "no seek until complete"); simpler first: answer `202` with `Retry-After` until done, then the file.
- **Cache:** `/cache/ID-PRESET.zmv`, oldest deleted past a size limit (a setting, 5 GB); a converted video is never
  converted twice.
- The player gets a "YouTube" view later (step 2): a search field, the list, a click plays
  `http://NAS:PORT/video/ID.zmv?preset=...`. Nothing the Amiga runs depends on the container beyond plain HTTP.
- Legal note for the partner: converting YouTube videos for personal viewing is between the user and YouTube's terms;
  the service is the user's own, as AmiTube's self-hosting is.

## 10. Tests

- **PC** (`tools/zmv-host-test.sh`, a host test with a script of its own): `zmconv` turns generated films (ffmpeg's
  `testsrc2`, a moving gradient, a still picture, a cut every second; a sine sweep and noise as sound) into `.zmv` at
  each preset and with PCM8 and ADPCM; `user/zmv.c` built for the PC with AddressSanitizer and UBSan decodes them;
  every frame's CRC-32 must equal the converter's own (its reconstruction, `zmconv --sums`), the ADPCM samples equal
  the converter's decoder's; hostile input (every header field out of range, truncated packets, codes past the end, a
  keyframe with SKIP, random bytes, 21,000 mutated files) is refused without a crash. `deep.c`'s `dp_chunky8` at scale
  1-4, clipped, against a plain loop (added to `tools/deep-host-test.c`). The assembler against the C on the PC through
  QEMU's 68020 in Python's unicorn while developing (3,000 random code streams, 400 ADPCM states; not a kept test).
- **FS-UAE** (`tools/player-test.sh`; an A1200 with 68020, 8 MB fast RAM, a pretend card of 800 x 600 as
  zmail-test runs Zenith, FS-UAE's A2065 through slirp): zenith-player `-B` on a medium and a small film (every
  frame's and the sound's CRC-32 equal to the PC's: the assembler decoders and the C one; the time a frame said, an
  emulator's figure), a damaged film refused frame by frame without a fault; in Zenith's session a small film played
  with `-v` (pictures shown and dropped, sndd's state read while it plays), screenshots at 1x, 2x and full screen, the
  same film from an HTTP server on the PC played and seeked (a new connection with a `Range`), again through a server
  that ignores ranges, a WAV, a damaged and a cut film played on.

## 11. Sizes and the minimum machine (budgets; measured in 12)

- Program: 37 KB (the kit shared); decoder tables 1 KB (blocks) and 4.3 KB (ADPCM), made at the first use; buffers
  sized by the film's header: the source 64 KB at first (a stream 128 KB, then about 4 s of it), grown to hold the
  index and the largest packet; the pictures' queue 3 s of the film (32-192 KB); the decoded frame `bw * 4 x bh * 4`
  (57.6 KB at 320 x 180, 14.4 KB at 160 x 90); the sound queue 2 s (44 KB at 22 kHz mono). Each big buffer is halved
  when the machine has no such block. A small film streamed takes about 250 KB.
- **Presets** (zmconv `-p`): `small` 160 x 90, 12.5 fps, 11,025 Hz mono ADPCM; `medium` 320 x 180, 12.5 fps, 22,050
  Hz mono ADPCM; `large` 320 x 180, 25 fps, 22,050 Hz stereo ADPCM. Their minimum machines are in 12.3.
- Zenith's own minimum stays (D70 12: a 68030 with 16 MB fast RAM and a graphics card); the player adds about 2 MB at
  `medium` while streaming.

## 12. As built (2026-12-16, branch `d78-video`)

### 12.1 What differs from the design

- **The picture's size in the window:** doubled automatically only on a 68040, 68060 or Emu68 (`zt_cpu_fast`); on a
  68020/030 at its own size (`x` doubles it). Showing costs more than decoding (12.3), four times as much doubled.
- **Showing is limited to two thirds of the time:** after a picture is shown, the next one is not shown before half
  the last one's showing time has passed (it is decoded and dropped). A machine too slow for the film shows fewer
  pictures, keeps the sound whole and stays usable (keys, the window); found when the emulated 68020 with a medium
  film at 2x starved every other program.
- **The sound catches the clock up, never the other way:** after a slow moment the clock may be past the sound
  written; writing "to catch up" made `snd_write` wait for sndd's ring for seconds. A clock more than a half past the
  written sound is set back to it.
- **Writing on sndd's beat (read from sndd.c, then measured):** sndd takes bytes only into the half that is not
  playing and seals it 15 ms before the playing half ends: a half sealed short is an underrun (a gap). Writing nearly
  two halves ahead (the first design) made `snd_write` wait for the playing half to end, up to a half, many times a
  second: the window and the pictures stalled; writing a little ahead in small pieces left halves short whenever the
  loop was held up. Now the player writes whole halves: the two first at once (the ring is empty), then halves until
  one waits: it returns the moment a half ends, which gives the beat and the clock (the half written before it starts
  playing then); from there a half is written every half's time a few ms after each boundary (the loop wakes for
  it), never waiting and always long before the seal. Late by more than half a half, the beat is taken again.
- **A full picture queue starts playing** (it would wait for sound that cannot be read until pictures go: a
  deadlock found in the first runs).
- **The ADPCM loop went to assembler too:** in C it took 40 % of the emulated 68020 at 22 kHz (12.3).
- **The bar:** Play/Pause, the time ("..." while buffering), the seek slider, the volume slider, Open, Full; the
  window fits an 800-pixel screen.
- **Esc out of full screen gave the keys to nobody:** a `WK_OVERLAY` window took the keys and its close left the
  focus empty, so `q` went nowhere. displayd now gives the keys back to the window that had them before the overlay
  (if it is still shown): one field in the server's window record and a few lines in `DPY_WIN_CLOSE`; the calendar
  pop-up (D73) and the region picker (D72) gain the same.
- **Memory on an 8 MB machine:** the first runs asked 1 MB for a stream and 512 KB for the queue and were refused on
  the test's 8 MB A1200 with Zenith's session (the deep screen and the pretend card take 2.6 MB each at 1024 x 640;
  90-240 KB were free while a film played); now the buffers follow the film's header (section 11) and are halved when
  no such block is there, and the test's card is 800 x 600.
- **A picture never makes the sound late:** `DPY_PIXELS` is a synchronous call that takes 60-450 ms on the emulated
  68020, and the player writes no sound meanwhile. So the halves are 320 ms, and a picture whose showing (as long as
  the last one took) would end after the next half is due is not shown (dropped). (The "request's own cost" and the
  bands that made a picture take 10 s were the sound's wrong half size of 12.5, not the server.)
- **`-v -v`** traces each frame (decoded, late, refused) and the queue twice a second, for tests and debugging.
- The program is 36.7 KB (ZEXL, the kit shared), memory 70 KB plus the buffers (section 11).

### 12.2 Sizes of films (zmconv, the PC, generated test pictures)

| Film (8 s unless said) | small 160 x 90 | medium 320 x 180 | CDXL at the same size |
|---|---|---|---|
| ffmpeg `testsrc2` (moving bars, text, a gradient), 6 s with a tone | 26.6 KB/s | 64 KB/s (58 picture) | 180 / 720 KB/s |
| `mandelbrot` zoom (fine detail everywhere) | 34 KB/s (64 uncapped) | 92 KB/s (183 uncapped) | |
| `life` (cells changing everywhere) | 34 KB/s (44 uncapped) | 79 KB/s (111 uncapped) | |

"Uncapped": `-b 0`; the presets' limits are 40, 100 and 180 KB/s for the picture (sound adds 5.5 KB/s small, 11
KB/s medium, 22 KB/s large). Conversion runs at 0.4-1 x real time on the PC (one core, numpy).

### 12.3 Decode and show times (FS-UAE, the A1200's 68EC020 at 14 MHz cycle exact, 8 MB fast RAM: an emulator's
figures, ranking costs; not a claim about real hardware)

| What | Time |
|---|---|
| medium frame (320 x 180, `testsrc2`), assembler | 10.6 ms average (8.3-28.0) |
| the same in C (gcc -O2) | 32.0 ms (25.6-78.9): the assembler is 3 times as fast |
| small frame (160 x 90), assembler | 4.3 ms (3.4-10.4) |
| IMA ADPCM in C, a second of 22,050 Hz mono | 399 ms (40 % of the CPU) |
| the same, 11,025 Hz mono | 200 ms |
| IMA ADPCM in assembler (two tables, inlined), a second of 22,050 Hz mono | 131 ms (13 %) |
| the same, 11,025 Hz mono | 66 ms |
| showing a small frame at 1x (the server's look-up into the deep screen and the kept copy, the push to a 32-bit pretend card), the request's whole time | 55 ms |
| the same doubled (320 x 180 on the card) | 140 ms |

So on the emulated 68020 the decoding is cheap and the showing is the limit: a small film plays with its sound and
about 3-4 pictures a second at 1x and 2 doubled (every picture decoded, the rest dropped; the pictures yield to the
sound), a medium one about 1-2. A request has a large cost of its own in the server besides its pixels (4-row bands
made one picture take 10 s: found in 12.5 to be the sound's half size, not the server). Sound gaps (sndd's underruns)
in a 10 s small film in the session: 10-25 from a file, 1 from a stream; a WAV alone: none (now none: 12.5). A 68030
at 50 MHz is about four to five times as fast at such loops (the knowledge base's cycle notes), so medium at 1x is about 8-12 pictures a second there and small all of
them; doubled needs a 68040/060 or the PiStorm. Minimum per preset (estimates from these figures, to be measured on
the partner's 060 and PiStorm): small: Zenith's own minimum (a 68030 with 16 MB and a card); medium: a 68030/50 at 1x
with dropped pictures, a 68040/060 for all of them; large (25 fps): a 68060 or the PiStorm.

### 12.4 Open points

- **Showing is still dearer than decoding on the 020** (12.5): what is left is the 32-bit look-up and write itself.
  Ideas not done: a 16-bit card's palette table (such cards push as before: no straight path yet); a player-side hint
  of the changed blocks would need a new request (`DPY_PIXELS` is frozen).
- **Sound gaps:** fixed for files (12.5: the half's size; 0 in every run). The HTTP stream in `tools/player-test.sh`'s
  full run still gaps (31 in its run, with decoding 3 times slower than usual: something else takes the processor
  then, netd or slirp in warp); the same stream alone played with 0 (2 around a seek). To trace with `-v -v -v`.
  The halves could be shorter again (240 ms) now that nothing blocks.
- **The kept copy** exists only while the window is partly covered; a covered player draws the picture twice (the
  visible parts and the copy), as every drawing does.
- **Measured on real machines:** none yet. The 060 and the PiStorm (its HVS) should be timed with `-B` and `-v`.
- **https streams** (the TLS helper) and **a "YouTube" view** (search, a list, the NAS service of section 9): step 2.
- **Sound files:** MP3 and modules are not played here (D70 11.6's MP3 measurement and the music player, BBMP).
- **zmconv's speed:** the ADPCM encoder is pure Python (about 0.3 M samples a second); a long video's sound takes a
  minute. A C helper or numba would help the NAS.

### 12.5 Showing and the sound's gaps, profiled and fixed (2026-12-17, branch `d81-yt`)

Measured in FS-UAE's A1200 (68EC020 14 MHz cycle exact, 8 MB fast RAM, the 800 x 600 32-bit pretend card of
`tools/player-test.sh`), the test film `testsrc2`: an emulator's figures, ranking costs; not real-hardware speeds.
Profiled with timers around each part of `DPY_PIXELS` in the server and, in the player, each half's write against its
due time, a timeline of the loop (`-v -v -v`) and the processor's time by program (the kernel's counts, `-v`).

**Where the time went:**
- **The sound's gaps were the player's, not the server's:** the player wrote halves of the file's rate x 320 ms
  (3,528 frames at 11,025 Hz) while sndd's half is its real rate x 320 ms, even (3,524 at 11,015 Hz). The 4 frames
  left over made every write wait for the next half to end: each `snd_write` blocked ~310 ms, the loop spent most of
  its time there (the processor 65 % idle while pictures were dropped), and a half came late whenever anything else
  took a while. That was also "the request's own cost" of 12.1/12.4: 4-row bands fed the sound between them, so each
  band waited a half. Now the player writes exactly sndd's half (its rule: the stream's rate x ms / 1000, even) and
  steps its beat by the half's own E-clock time (frames x period / 5): **0 gaps** in every run (small 1x and 2x, medium),
  every half written within 25 ms of its time.
- **Reading held the sound up too:** the loop read and decoded all buffered packets before writing a due half (up to
  300 ms on the 020; a 4 KB read is 20-30 ms there, a packet's ADPCM a few ms), and copied each sound byte into the
  queue with a modulo (a `divu.l`, 44 cycles, per byte). Now a due half is written between every packet, read, decode
  and picture (`feed()`), and the queue is filled by two copies. An HTTP stream's pump drained all the socket had (up
  to the 128 KB buffer) in one call, up to 1.7 s on the 020 with 31 gaps in the test's stream run; now one read with
  data a call (8 KB): 0 gaps playing, 2 around a seek (the stream reopened).
- **In the server, the conversion and the push:** a small picture at 1x took 32 ms in the request (the palette's
  look-up into the deep screen 30 ms: ~2.1 us a pixel in C; the palette's bytes 1.2 ms) and then 19 ms of push in the
  pass after it (~1.3 us a pixel), during which the player (nice 0, below displayd's -5) waits; doubled 47 + 60 ms. The
  kept copy cost nothing here: a window wholly on the screen has none (win.c frees it), so "every frame is drawn
  twice" did not hold for an uncovered player.

**What changed (internal; `DPY_PIXELS`' interface is as frozen):**
- `deep.c`: the rows in assembler (`move.b (a0)+,d0` / `move.l (a1,d0.w*4),(a2)+`, a doubled pixel written into both
  of its rows in one loop): 1.64 us a pixel at 1x. `dp_chunky8c` writes each pixel into a 32-bit card's memory in the
  same loop (the push's work without its read).
- `draw.c`: `DPY_PIXELS` writes the card at once (no damage, nothing to push) when a show now would not be held (no
  theme hold, no expose wait), the card is 32-bit in the deep screen's order and unscaled, and no overlay piece
  (shadow) or pointer meets the part; otherwise the push as before. Other cards (16-bit, 8-bit) push as before.
- `win.c`: **the last picture is kept** (its source bytes, up to 128 KB, with the palette and place): the next one of
  the same window, size, place and palette draws only what changed, each band of 4 source rows from its first to its
  last changed long (`cmpm.l`/`dbne` scans from both ends). On the test film 40-45 % of the picture is drawn (21 % of
  its blocks change, but spread). It is forgotten whenever the screen changes over the picture (`dirty_add`, which
  everything that changes the screen goes through; the pointer's own damage excepted), anything is drawn into that
  window over it (`each()`, `O_COPY`, so the kept copy too) or any window changes (`calc_vis`); freed with the window.
  Splitting a band into several runs drew 30 % but cost more in parts than it saved.
- `displayd.c`: the palette taken a long at a time (0.85 ms).
- `ztgallery pixcheck` (in `tools/player-test.sh`): a picture drawn whole, changed in blocks, under a window that goes,
  under the program's own fill, with another palette, with the pointer over it, doubled: every pixel read back from the
  pretend card, 0 wrong.

| Showing a picture, the player's round trip (and pictures shown of 125) | before | sound fix | now |
|---|---|---|---|
| small 160 x 90 at 1x | 55 ms (25), 10 gaps | 48 ms (80), 0 | 35 ms (98), 0 gaps |
| small doubled | 132 ms (15), 10 gaps | 103 ms (40), 0 | 65 ms (55), 0 gaps |
| medium 320 x 180 at 1x | 153 ms (7), 11 gaps | 153 ms (26), 0 | 111 ms (31), 0 gaps |

("Now" at 1x from `tools/player-test.sh`; doubled and medium from the build with the server's timers, a little
slower.) In the server a small picture at 1x now takes ~33 ms in the request and ~2.5 ms of push (was 32 + 19); doubled
~52-65 (was 47 + 60). **Still more than decoding** (4.4 ms small, 12 ms medium): on this emulated 68020 a 32-bit pixel
costs ~1.6-2.2 us to look up and write twice (deep screen and card), and comparing the kept bytes is a few ms a
picture; the goal "showing no dearer than decoding" is not reached on the 020 at 1x for a film that changes everywhere.
A 68030/50 should be 4-5 times as fast at these loops (to be measured), and a film with still parts draws less.
