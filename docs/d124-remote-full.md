# D124: external rendering made fully usable (design note)

Revision 1, 2026-12-22, branch `d124-remote-full` (from main `c4017460`). The partner's words (2026-12-22, through the
main session): even a PiStorm Amiga is too slow for the modern web; native rendering should stay semi usable, "with
the option of using a PC/Mac/NAS as an external renderer. But I still want full usability, downloading files, web demo
with sound and so on." D119 (docs/d119-remote-render.md) built the picture, the maps and the input; its first round
refused downloads, was silent, sent everything in the clear and passed only some keys. This note adds what was left
out, in the main session's order: downloads, uploads, sound, smooth animation, then the rest of D119's open list
(encryption, the canvas refetch, the clipboard, the keys). Facts marked *read* come from this branch's code or
Firefox's answers (Firefox 160 on the PC), *measured* name their test, the rest is *proposed*.

## 1. In plain words

- **Downloads.** A click on a download (or a link to a file Firefox does not show) is fetched by Firefox on the
  server and streamed to the Amiga while it comes, in pieces of at most 16 KB; the Amiga writes each piece to the file
  at once, so a file of any size never sits in the Amiga's memory. Where it goes, the progress in the status line,
  "Save as" when `download-ask yes`, the bar with "Show in Files" at the end and Ctrl+J: exactly zenith-web's own
  downloads (zdl.c). Cancel in the chooser stops it on both sides.
- **Uploads.** A click on a page's "Choose file" opens the Amiga's file chooser; the chosen file goes to the server
  and Firefox puts it into the page's field as if it had been chosen there. A file (or several) dragged from Files
  onto the page is dropped on the page the same way (drop zones of upload pages work).
- **Sound.** The page's sound (music, a video's sound, a web demo's Web Audio) is captured on the server, made 8-bit
  at 11 kHz stereo (what Zenix's sound server plays without converting), streamed and played through sndd, kept in step
  with the picture. Muting (F8) and volume (Shift+F8 / Shift+F9) in the viewer; nothing is sent while muted.
- **Animation.** A page that keeps moving (a canvas demo, a scroller) is captured again as soon as the Amiga has shown
  the last picture, up to 25 pictures a second, only the changed parts sent; a slow Amiga simply shows fewer pictures
  and is never behind. A half-resolution mode (`render-scale 2`: a quarter of the bytes and of the decoding, each
  pixel drawn twice as wide and tall by the display server) and fewer colours make it faster.
- **Encryption.** On by default (`render-encrypt auto`): everything the Amiga sends (typed text, passwords, the
  addresses, clicks) and every text the server sends (addresses, titles, link and field maps, the clipboard, the files'
  names) is encrypted with ChaCha20-Poly1305; on a 68020 or 68030 the pages' pixels, sound and the files' bytes travel
  in the clear, because encrypting them would cost it more time than drawing them; on a fast Amiga (measured) they are
  encrypted too. `render-encrypt private`, `all` or `off` choose by hand.
- **Clipboard.** Ctrl+C copies the page's selected text to the Amiga's clipboard; Ctrl+V pastes the Amiga's
  clipboard into the page (or into the field typed on the Amiga).
- **Keys.** Every key a page could want reaches it: letters and keys on a page without a text field (games, demos),
  held keys (a key's press and release, not a tap), Tab and Return for the page's own focus, the arrows and Space as
  Firefox itself treats them, F2-F4 and F9-F10 when the keys file leaves them free.
- **What it costs.** Nothing for anyone who renders natively. The viewer grows by the size said in section 12; its new
  buffers (the sound ring, a download's state, the keys of an encrypted link) are made only when that thing is used.

## 2. Existing work first

| Project | What it does | Taken |
|---|---|---|
| **Browservice** (D119 section 2) | downloads confirmed on a button and served to the old browser; uploads by a pop-up form | the order (the server holds the file, the client takes it); not the HTML transport |
| **WebDriver BiDi in Firefox 160** (*read*: tried on the PC, 2026-12-22) | `browser.setDownloadBehavior {type: "allowed", destinationFolder}`; events `browsingContext.downloadWillBegin` (url, suggestedFilename) and `browsingContext.downloadEnd` (status, filepath); `input.fileDialogOpened` (the field's element reference, `multiple`) and `input.setFiles` (files of the server's disk into a field: the page's `change` fired, `files[0].size` right) | all of it: no extension, no patched Firefox |
| **PulseAudio's null sink** (also PipeWire's pulse server) | a sink that plays nowhere; its `.monitor` source records what is played into it; `PULSE_SINK` in a client's environment chooses its sink; `parec` records a source in any rate and format | the capture on Linux and in Docker |
| **RFB's QEMU audio extension, Guacamole's audio stream** (*read*: their published protocol descriptions) | PCM in the session's own stream, the client buffering | the shape (sound as messages in the one connection); not their formats |
| **IMA ADPCM** (the IMA's 1992 recommendation, public) | 4 bits a sample, a table of 89 steps | the optional low-bandwidth coding |
| **TLS 1.3's PSK-only mode** (RFC 8446 2.2) and **ChaCha20-Poly1305** (RFC 8439) | keys from a shared secret, an AEAD per record | the shape of the seal (section 8); not TLS itself |

The server stays standard-library Go: Go has no ChaCha20-Poly1305 in its standard library (it is in
golang.org/x/crypto, a module from the network), so the server carries its own, about 150 lines, tested against RFC
8439's vectors. The Amiga uses Monocypher's `crypto_chacha20_ietf` and `crypto_poly1305` (already in `crypto/`).

## 3. The shape: one program, its new parts made when used

The viewer stays one program (`/bin/zenith-web-remote`). Each new function is a small file of its own, linked in:
`zrdl.c` (downloads and uploads), `zrsnd.c` (sound), `zrseal.c` (the seal). They were weighed against a ZPT1 part
(D113, loaded on demand as SVG is): the part loader alone (zpart.c with its relocation and import table) is about the
size of the code it would hold off (section 12), and a part pays a file read at its first use. So: linked in, and
every buffer made at first use and freed when that use ends (section 12's memory figures). The keys stay
zenith-web's file (four new actions, section 10).

## 4. Downloads

**The server.** Firefox's downloads are allowed into `DATA/downloads/` (`browser.setDownloadBehavior`, and the
profile's prefs say the same: `browser.download.dir`, not in a temporary folder, so the file grows where the server
looks). `downloadWillBegin` of one of a session's tabs:

- a viewer without D124's messages: the download is answered as in D119 (the status "A download was refused...", the
  file removed when Firefox finishes it);
- otherwise `S_DLBEGIN` (id, the size if known, the suggested name, the address) and the server follows the file
  as Firefox writes it (`NAME.part` while it comes, then `NAME`: the newest `.part` in the folder whose name begins
  with the suggested name's stem; polled every 100 ms), sending `S_DLDATA` pieces of at most 16 KB while the Amiga's
  unacknowledged bytes stay under 64 KB (`C_DLACK` after each piece written: the credit). `downloadEnd`
  (`complete`) and every byte sent: `S_DLEND` 0 and the file removed; `canceled`/failed: `S_DLEND` 1 with why.
  `C_DLSTOP`: nothing more is sent, the file is removed when Firefox lets it go. At most 4 downloads a session, the
  others refused with the reason; a session's end removes its files.
- The download's own picture: none. Firefox's page stays as it was (a download never navigates).

**The Amiga.** `S_DLBEGIN` makes the file exactly as zdl.c does (the downloads folder, the name cleaned, `-1`, `-2`
before the extension when taken, `download-ask` asking where while it comes, the move afterwards, "Show in Files"),
with no buffer of its own: each `S_DLDATA` is written from the receive buffer straight to the file and
acknowledged. The status line says "Downloading NAME: X of Y KB" every 250 ms; a failed write (a full
disk) stops it with `C_DLSTOP` and the bar's reason; at the viewer's end, unfinished downloads are stopped and their
files removed (zdl.c's rule). Ctrl+J (the action `downloads`) shows the folder in Files. **The code is zdl.c's**: its
naming, chooser and end are moved into functions both programs call (`zdl_new`, `zdl_chosen`, `zdl_finish` in a file
both link, `zdlcore.c`), so the two browsers cannot drift apart.

## 5. Uploads and drops

**A file field.** Firefox's `input.fileDialogOpened` (no dialog appears in headless Firefox; the event carries the
element's reference) becomes `S_FILEASK` (id, several allowed, the field's `accept`). The viewer opens the kit's
chooser (`zt_choose`, "Choose a file to send"); the answer is `C_UPBEGIN` (id, kind 1, the number of files: 0 when
cancelled), then for each file `C_UPFILE` (size, name) and its bytes in `C_UPDATA` pieces of 16 KB, read and sent a
piece per turn of the main loop (the window stays alive; the status line counts), then `C_UPEND`. The server writes
the files to `DATA/uploads/sN/ID/` and calls `input.setFiles` with the element and their paths: the page sees a
user's choice (its `change` event, `files`). The files stay until the session ends (a page may read them later, at
submit), then are removed. Limits: 16 files, 1 GB a file, the name cleaned (no folders).

**A drop.** The viewer's window takes drops (`WF_DROP`); a drag of files from Files let go over the page
(`EV_DROP` `DROP_DROP`, the paths read with `DND_GET`) sends `C_UPBEGIN` kind 2 with the place, then the files as
above. The server makes a hidden file field in the page, `input.setFiles` into it, and dispatches `dragenter`,
`dragover` and `drop` at that place with a `DataTransfer` holding the field's files (the events a user's drop
fires), then removes the field. A page that only reads drops through its own drag-and-drop library sees an ordinary
drop.

## 6. Sound

**Capture on the server (Linux and Docker, built).** At Firefox's start the server makes a null sink of its own
(`pactl load-module module-null-sink sink_name=zenith-render-PID`, not the default sink; the desktop's own sound is
not touched) and starts Firefox with `PULSE_SINK` set to it and its volume pref at 1.0 (in D119 Firefox was muted:
with no sink the pref stays 0.0, so the PC's speakers never play the Amiga's pages). A session that asks for sound
(`C_SOUND`) gets a recorder: `parec --device=SINK.monitor --format=s16le --rate=RATE --channels=2 --raw
--latency-msec=20` (pulse resamples), read in pieces of 40 ms, made 8-bit (rounded, clipped), and sent as `S_AUDIO`
with the server's time of the piece's first sample; a piece of silence is not sent. The viewer therefore
takes sndd's channels when the first piece comes and gives them back after 5 s without one (2026-12-25: an open page
held them all the time); refused, it says sndd's reason once and tries again every 5 s. When Firefox ends, the sink is
unloaded; sinks left by a server that died are unloaded at the next start (their PID gone). Docker: the image adds
`pulseaudio` and `pulseaudio-utils`; with no pulse server to talk to, the server starts a private `pulseaudio`
(`--daemonize=no --exit-idle-time=-1 -n` with the native protocol on a socket in `DATA/pulse/` and the null sink)
and points Firefox and `parec` at it (`PULSE_SERVER`). No `pactl`: the server says "sound: not available (no
PulseAudio or PipeWire)" in its log and answers `S_SOUND` 2 with that reason.

**One Firefox, one sound.** The sink is Firefox's, not a tab's: the server gives the sound to one session at a time
(the first that asks; another gets `S_SOUND` 2 "the sound is with another Amiga" until the first mutes or ends). A
page of another session that plays sound meanwhile is heard on the first Amiga: said in the install guide; most homes
have one Amiga on one server, and `-sessions 1` makes it exact.

**Windows and macOS (designed, not built).** Windows: WASAPI's process loopback (Windows 10 2004+,
`ActivateAudioInterfaceAsync` with `AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK` for Firefox's process tree) gives
exactly Firefox's sound; from Go it is COM through `syscall` without cgo, about 500 lines, and cannot be tested here
(no Windows): left as the next step, the server says "sound: not on Windows yet". macOS: no API records one
program's sound without a virtual device (BlackHole) or ScreenCaptureKit (macOS 13+, Objective-C, cgo): not built;
the guide says that a Mac server is silent.

**The coding.** `render-sound pcm` (the default): 8-bit signed stereo at 11,025 Hz, 22 KB a second, which the viewer
writes to sndd as it comes (zaudio's format: no conversion, no decoding). `render-sound adpcm`: IMA ADPCM, 4 bits a
sample (5.5 KB a second), for a serial line or a busy link; the viewer decodes it (a table look-up, two adds and a
clamp a sample: section 12 has the measured cost). `render-sound off`: nothing asked.

**Playing and keeping in step (the viewer).** A sndd stream (`snd_open(11025, SNDF_STEREO, volume, 200)`: two halves
of 200 ms) is opened at the first piece and closed when muted or at the end. Pieces go into a ring of 1 s (22 KB,
made at the first piece) and from the ring into sndd as sndd takes them (`snd_info`'s room, as zaudio does), after
every message the viewer handles (a big frame's rectangles do not starve it). Each `S_FRAME` carries the server's
capture time (`S_FRAME` grows by `u32` time, section 7); the viewer keeps the picture's delay (when it was shown,
minus when it was captured, smoothed over 8 frames) and the sound's (when a piece will be heard, from sndd's frames
ahead, minus when it was captured). While pictures come (one in the last 2 s), the sound waits in the ring for the
picture when it is early, and pieces are dropped when it is more than 150 ms late; the wait is at most 1 s (on a stock
020 a whole frame can take longer: then the sound stays at most 1 s behind live and the pictures are what they are).
With no picture moving, the sound plays as soon as it comes (the least delay).

## 7. The protocol: what grows (version 1 as designed; version 2 since 2026-12-24, section 8's keys)

Old viewers and old servers keep working: a new viewer says it knows D124's messages with a hello flag; the server
sends them only to such a viewer, and old servers skip the new messages by their length (D119 5).

**Hello.** `C_HELLO`'s flags grow: 16 (`CF_D124`: the client knows this note's messages, the `S_PIXELS` scale and
`S_FRAME`'s time), 256 (seal private), 512 (seal all). After the client's name an optional `u8` scale (1-4; missing
or 0: 1). `S_HELLO`'s flags: 2 (the server seals), 4 (it has sound). `S_WELCOME`'s flags: 1 sealed (private), 2
sealed (all), 4 D124's messages on. A viewer that asked for a seal and gets a welcome without it closes the connection
and says so ("the render server does not encrypt: update it, or set render-encrypt off"): never a silent downgrade.

**Grown messages.** `S_FRAME` + `u32` the capture's time (ms since the session began, the server's clock), `u8` the
scale. `S_PIXELS`' second reserved byte (after the coding) is the scale for a `CF_D124` client: the rectangle is in
the view's pixels, its bytes are `(w / scale) x (h / scale)`, drawn by `DPY_PIXELS` with that scale. `S_FILL` and
`S_COPY` stay in the view's pixels.

**New client messages (48-57).**

| Type | Name | Payload |
|---|---|---|
| 48 | `C_KEYEV` | `u8` 1 press, 2 release, `u32` key (`C_KEY`'s codes), `u16` qualifiers |
| 49 | `C_DLACK` | `u32` download id, `u32` bytes written so far (the credit) |
| 50 | `C_DLSTOP` | `u32` download id |
| 51 | `C_UPBEGIN` | `u32` id (`S_FILEASK`'s; 0 a drop), `u8` kind (1 a file field, 2 a drop), `s16` x, y (a drop's place), `u8` files (0-16; 0 cancelled) |
| 52 | `C_UPFILE` | `u32` size high, `u32` size low, text: the name |
| 53 | `C_UPDATA` | the bytes (at most 16 KB) |
| 54 | `C_UPEND` | `u8` 1 complete, 0 abandoned |
| 55 | `C_CLIP` | `u8` 1 copy (the page's selection: `S_CLIP` answers), 2 paste (text follows: put at the page's focus), 3 cut |
| 56 | `C_SOUND` | `u8` 0 off, 1 on, `u16` rate (4,000-28,000), `u8` channels (1, 2), `u8` coding (0 8-bit signed, 1 IMA ADPCM) |
| 57 | `C_SCALE` | `u8` 1-4: the server answers with a whole frame |

**New server messages (64-70).**

| Type | Name | Payload |
|---|---|---|
| 64 | `S_DLBEGIN` | `u32` id, `u32` size high, `u32` size low (both 0xFFFFFFFF: not known), text: the name, text: the address |
| 65 | `S_DLDATA` | `u32` id, the bytes (at most 16 KB) |
| 66 | `S_DLEND` | `u32` id, `u8` 0 complete, 1 failed, 2 stopped, `u32` bytes high, `u32` bytes low (all sent), text: why |
| 67 | `S_FILEASK` | `u32` id, `u8` flags (1 several files), text: the field's `accept` |
| 68 | `S_CLIP` | text: the page's selected text (`C_CLIP` 1 or 3) |
| 69 | `S_AUDIO` | `u32` time (ms, as `S_FRAME`'s), `u8` coding, `u8` channels, `u16` rate, `u16` frames; coding 1: per channel `s16` predictor, `u8` step index, `u8` 0; then the bytes |
| 70 | `S_SOUND` | `u8` 0 off, 1 on, 2 not available, text: why or what |

## 8. Encryption: the seal

The token both sides already share (D119 5.1, never sent) keys the link. TLS through tlspipe was weighed: its
X25519/ECDSA handshake is 5-25 s on the emulated stock 68020 (D21's figures), the bytes would pass through a second
process (another copy of every frame), and a certificate to pin would need its own setup on the server. The seal uses
the token instead, as TLS 1.3's PSK-only mode does:

- **Keys (protocol 2, 2026-12-24):** `K_c = HMAC-SHA256(token, "zenith-render seal C" || nonce || cnonce)`, `K_s =
  HMAC-SHA256(token, "zenith-render seal S" || nonce || cnonce)`; nonce is `S_HELLO`'s 16 random bytes, cnonce the 16
  random bytes the viewer puts into `C_HELLO` after the proof, both fresh for every connection, so the keys are too.
  (As designed, protocol 1, the keys hung on the server's nonce alone: someone who had recorded a session could answer
  the viewer with the recorded `S_HELLO`, and the viewer then sealed what was typed with the recorded session's keys
  and counts, one key stream for two texts: audit 2026-12-24 userland-05. The version went from 1 to 2 with the
  change; a viewer and a server of different versions refuse each other in words: the server with `S_REFUSE` "protocol
  version 1 (this server speaks 2: update the older of Zenith Web and zenith-render)", the viewer with "an older
  zenith-render: update it on the PC". Tests: `go test` TestSealReplayedHello, tools/host/zrseal-test.sh.) `K_c`
  seals what the client sends, `K_s` what the server sends.
- **A sealed message:** its type byte has the top bit set (types are below 128); the payload is ChaCha20-Poly1305
  (RFC 8439) of the plain payload, the 16-byte tag after it, the length counting both; the 12-byte nonce is 4 zero bytes
  and the count of sealed messages already sent that way (`u64`, big-endian, from 0); the associated data is the
  5-byte header (the length and the type with its top bit). A wrong tag, a count out of step or a sealed message in an
  unsealed session ends the connection.
- **What is sealed:** with `private`, every message after `S_WELCOME` both ways but the bulk: `S_FRAME`, `S_FILL`,
  `S_COPY`, `S_PIXELS`, `S_END`, `S_AUDIO`, and a file's bytes (`S_DLDATA`, `C_UPDATA`; the file's name and address
  are sealed); with `all`, every message after `S_WELCOME` both ways. Each side refuses an unsealed message where a
  sealed one is due. (Revision 2: in the first build the files' bytes were sealed too: a 512 KB download came at 13
  KB/s on the emulated 020, the seal's own speed.)
- **The nonce never repeats:** the keys are new with every connection (made from `S_HELLO`'s 16 bytes from the
  server's cryptographic random source; the server refuses the connection if that source fails), each direction has
  its own key, and a direction's count only grows (64 bits: no session comes near it), so no key ever meets the
  same 12-byte nonce twice.
- **What it does not give:** forward secrecy (whoever later learns the token can read a recording of the link: the
  token is a long random secret in a mode-600 file on both sides, as an SSH key is), and with `private` the pictures
  and sound and the files' bytes can be seen or changed by someone on the network (never the typed text, the
  passwords, the addresses, the files' names or the clipboard). Said in the guide and the Rendering tab.
- **Its cost on the Amiga:** ChaCha20-Poly1305 runs at 16 KB/s on the emulated 020 (D21, FS-UAE): `private` seals
  only a few hundred bytes an action, `all` would add about 1.7 s to a 27 KB first view on a stock 020. The default
  (`auto`, the main session 2026-12-22) measures the seal once a session (50 ms of sealing) and takes `all` at 300 KB/s
  or more (a 68040, a 68060, the PiStorm), else `private`. Section 14 has the measured figures.

## 9. Animation

- **Captures follow the Amiga.** While the picture keeps changing (two changed captures in a row), the next capture
  is taken the moment `C_ACK` comes, if `1/render-rate` has passed, else at that time; a still page falls back to D119's
  slowing down. A slow Amiga sees fewer pictures, each the newest, never a queue (one frame in flight, D119).
- **`render-rate`'s default becomes 25** (was 5): the Amiga's acknowledgement is what paces the pictures, and a still
  page sends nothing; the setting stays to cap a slow line.
- **Half resolution** (`render-scale 2`, also 3 and 4; `C_SCALE` at run time): Firefox draws the page at the view's
  CSS size with a device pixel ratio of zoom / scale, so its screenshot has a quarter of the pixels; the server's
  diff and coding work on that, and the viewer hands `DPY_PIXELS` the small rectangle with `scale` 2: a quarter of the
  bytes, the decoding and the palette look-ups. Links, fields and the pointer stay in the view's pixels (the server
  converts).
- **Fewer colours:** `render-colours 16` (D119) and, on the chipset's screen, its pens; nothing new.
- **What decides the speed** (section 12, measured): the display server's 8-bit look-up per pixel and the decode, so
  the bytes a frame changes. A test page (`remote/testdata/demo.html`: a 320 x 160 canvas plasma, a sine scroller, a
  Web Audio tune of its own) is measured at 1x and 2x on the emulated 020, and on the emulated 060 as an upper figure;
  the PiStorm's figure is estimated from them (Emu68 is not a real 68k: no claim).

## 10. The rest of D119's list

- **The canvas fetched again after an expose.** The kit fills every damaged rectangle with the window's colour before
  a canvas's paint (zt.c `rect_draw`). A canvas flag `ZWX_OWN` (libzt): the kit does not fill a canvas that draws all
  of itself; the viewer then fills only what an `EV_EXPOSE` really lost (the hook keeps the exposed rectangles) and
  asks for that again; a redraw of the kit's own (a relayout without a new size, a theme's repaint of the frame) leaves
  the picture as it is and asks for nothing.
- **The clipboard both ways** (actions `copy` Ctrl+C and `paste` Ctrl+V; `cut` Ctrl+X): section 7's `C_CLIP` and
  `S_CLIP`; the server reads the selection (a field's selected part, else the document's) and pastes with the page's
  `insertText` command (a page's own editor sees an ordinary paste), keys typed as a fallback. Text only, at most 8 KB
  each way (D119's text limit).
- **Keys:** a key with no action in the keys file goes to the page (D119 sent only keys of a focused field):
  printable keys, Return, Tab, Backspace, Delete, Esc, the arrows, F1-F10 left free; sent as `C_KEYEV` press and
  release (a held key stays held for the page). The actions `up`, `down`, `left`, `right`, `page_up`, `page_down`,
  `top`, `end` send the key Firefox scrolls with (the arrow, Page Up/Down, Home/End: a game gets them, a document
  scrolls as in Firefox) instead of D119's scroll by pixels. New actions: `sound` (F8, mute), `volume_down` (S-F8),
  `volume_up` (S-F9), `copy`, `paste`, `cut`: both browsers' keys file (zenith-web ignores the sound ones).

## 11. Settings (zset.c's table: new lines only)

| Setting | Values | Default | What |
|---|---|---|---|
| `render-sound` | `off`, `pcm`, `adpcm` | `pcm` | the page's sound, 8-bit (22 KB/s) or ADPCM (5.5 KB/s) |
| `render-volume` | 0-64 | `64` | sndd's volume for it |
| `render-scale` | 1-4 | `1` | the picture at 1/scale of the view's pixels (faster animation) |
| `render-encrypt` | `auto`, `off`, `private`, `all` | `auto` | section 8 (`auto`: `all` when this Amiga seals 300 KB/s or more) |
| `render-rate` | 0-25 | `25` (was 5) | section 9 |

The options window's Rendering tab gets the four new choices.

## 12. Sizes, costs and tests (figures filled in by the build, section 14)

- **Tests.** `go test` in remote/ (the seal against RFC 8439's vectors and both ways, ADPCM against a reference
  decoder, the scale's rectangles, the download pieces and credit); `tools/render-host-test.sh` grows: a download of a
  2 MB file through the test client (bytes compared), an upload into a file field and a drop (the page's script reports
  name and size in its title), the clipboard both ways, a sealed session (`-seal private` and `all`, the picture
  still exact), sound (`-sound`: the demo page's tone captured, its frequency checked) where `pactl` works.
  `tools/render-test.sh` (FS-UAE) grows: a download to the Amiga (its sha256 compared), an upload of an Amiga file,
  the copy and paste, a sealed session, the demo page's frames a second at scale 1 and 2 (emulator figures), sound
  pieces played (sndd's own count).
- `tools/host/` builds the viewer's seal and ADPCM decoder on the PC against the Go side's output.

## 13. What is claimed (docs/claims.md, with the first commit of the build)

`C_HELLO`'s flags 16, 256, 512 and its trailing scale; `S_HELLO`'s flags 2, 4; `S_WELCOME`'s 1, 2, 4; the sealed
type bit 128; message types 48-57 and 64-70; `S_FRAME`'s time and scale; `S_PIXELS`' scale byte; the settings lines
of section 11; the keys actions `sound`, `volume_down`, `volume_up`, `copy`, `paste`, `cut`; libzt's `ZWX_OWN`; the
server's option `-sound auto|off` and its folders `DATA/downloads`, `DATA/uploads`, `DATA/pulse`; the null sink's
name `zenith-render-PID`; the test page `remote/testdata/demo.html`.

## 14. As built (2026-12-22, branch `d124-remote-full`)

Revision 2. What differs from sections 1-13, and what was measured.

**The server** (`remote/`): `seal.go` (the seal, RFC 8439 written here and checked against its vectors), `sound.go`
(the null sink, the private pulseaudio, the recorder, IMA ADPCM), `d124.go` (downloads followed as Firefox writes
them, uploads and drops, the clipboard, held keys, the scale), the test client's options `-seal`, `-scale`,
`-save`, `-upload`, `-listen-sound`, `-rate`, `-moving`. Changes from the design:
- **A file's bytes travel unsealed at `private`** (`S_DLDATA`, `C_UPDATA`; section 8, revision 2): sealed, a 512 KB
  download came at 13 KB/s on the emulated 020.
- **The palette of a rectangle of more than 256 colours** keeps its most frequent quarter exactly and never dithers
  it (frame.go): median cut over the whole rectangle made the background of a text page a shade off in whole tiles
  (the main session saw it on the files page; 13,705 pixels off by more than 2 levels against Firefox's own picture,
  154 anti-aliased edge pixels now, 0 on the PC's test of the same page). The tests compare with Firefox's picture at
  2 levels now, not only with the server's model.
- Firefox needs an absolute download folder (a relative one: no download at all, no event); a download's navigation
  never loads (the session's "loading" is ended by `downloadWillBegin`); a tab made while another session's tab closes
  can fail or be discarded: made again.
- Captures already followed the acknowledgements (D119's pending capture at `C_ACK`); D124 only raised `render-rate`'s
  default to 25.

**The viewer** (`zenith-web-remote`): `zrseal.c`, `zrxfer.c`, `zrsnd.c`, `zrint.h` beside `zremote.c`; `zdlcore.c`
(zenith-web's downloads, now shared: zdl.c is NetSurf's glue over it); `zr_adpcm` in `zrdec.c` (host-tested).
- The seal's speed is measured at every connection under `auto` (50 ms of sealing, the -v line "the seal runs at N
  KB/s here"); `all` at 300 KB/s or more.
- The sound: halves of 500 ms (a second in sndd, 22 KB of chip RAM): with 200 ms a moving view's decode starved it and
  a third of the sound was dropped; in step with the picture only while pictures come at 3 a second or more (with
  fewer the sound plays at once); the ring copies in runs (a division a byte cost a third of the 020).
- The network read yields to the window every 60 ms while a stream comes (Ctrl+Q waited a minute behind the sound).
- The canvas is `ZWX_OWN` (libzt, `__zl_abi_9`): only what the display server lost (`EV_EXPOSE`) or a moved canvas is
  filled and fetched again.
- Keys: a key no action has goes to the page pressed and released (`C_KEYEV`); a typed character goes without Shift
  (Firefox shifted `/` into `?`); the window losing the keys lets every held key go.
- The options tab: Picture (Full, Half), Sound (Off, 8-bit, ADPCM), Encryption (Auto, Off, Private, All); the server
  list's first line says what the chosen encryption leaves in the clear.

**Sizes.** `zenith-web-remote` 66,352 -> 90,392 bytes on disk (+24 KB: Monocypher's ChaCha20 and Poly1305 and the
seal about 5 KB, the sound with sndlib about 3.5 KB, downloads and uploads with zdlcore about 7 KB, the rest keys,
drops, clipboard, the scale); its new memory only when used: a second of sound ring (22 KB) and sndd's halves (22
KB of chip RAM) while sound plays, 16 KB while a file is sent, 4 KB of seal buffer. `zenith-render` (linux/amd64,
stripped) 4,292,768 -> 4,456,608 bytes.

### 14.1 Measured (2026-12-22/23)

**On the PC** (`tools/render-host-test.sh`, Firefox 160): every D124 check passes: sealed sessions both levels, a 2 MB
and a slow 1 MB download byte for byte (the slow one followed while Firefox wrote it), a file field and a drop, copy
and paste, held keys, the demo page exactly what the server says the client shows at both scales, 16.7 pictures a
second at scale 1 (31 KB a picture, sealed whole) and 20.3 at scale 2 (11 KB) as fast as the PC's Firefox captures,
the 440 Hz tone captured in 8-bit and ADPCM (433-437 Hz by zero crossings), the files page Firefox's own picture to 2
levels. `tools/host/zrseal-test.sh`: the viewer's seal byte for byte the server's (47 checks), ADPCM decoded as the
server decodes it.

**In FS-UAE** (`tools/render-test.sh`, at stock speed; **an emulator's figures, not a real Amiga's**), the files boot
all PASS on the A1200 with a 68EC020 at 14 MHz (8 MB fast, the A2065 through slirp, a 1024 x 640 pretend card):

| | 68020 (stock speed) | 68060 (FS-UAE, memory protection off) |
|---|---|---|
| the seal (ChaCha20-Poly1305) | 10-21 KB/s: `auto` takes private | 1,115 KB/s: `auto` takes all |
| a 512 KB download (unsealed at private) | 26 s (20 KB/s: the emulated link and the 020's TCP); sealed it was 39 s | (sealed) |
| the demo page, scale 1, 8-bit sound | 0.77-0.87 pictures a second (30 KB each) | 4.5 a second, sealed whole |
| the demo page, scale 2, 8-bit sound | 0.93-1.57 a second (11 KB each) | 6.1 a second |
| the demo page, scale 2, ADPCM sound | 0.47-0.53 a second | 4.0 a second |

The pace on the emulated 020 varies by about half between runs with the PC's load (the emulator keeps the PC's time
only while it can). The 020's limit is its link: about 20-50 KB a second through the emulated A2065 and the 020's
own TCP, so 8-bit sound (22 KB/s) and the pictures do not both fit: sndd's halves grew to 600 ms and still ran dry
(181-244 gaps in two minutes); ADPCM (5.5 KB/s) kept the sound nearly whole (11 gaps) at the cost of pictures (its
decoding on the 020). A real A1200 with the FA411 moves a few hundred KB a second (D119's estimate, not measured
here): ask for a measurement on it before choosing the 020's default coding.

**The PiStorm (estimated, not measured; Emu68 is not a real 68k):** the seal runs well above 300 KB/s there, so
`auto` seals everything; decoding and the display server's look-up cost little next to the 060's figures above, so
the pictures a second are set by the link and the PC's capture: about 4-6 a second at scale 1 and 6-10 at scale 2 if
the network carries 150-300 KB a second, up to the PC's 16-20 with a faster one.

## 15. Found on the way, left for the main session

1. **ztgallery's pretend card under memory protection.** `ztgallery -fb` (and `dpytest -fb`, `zenproof`) writes the
   boot's hardware table at `HWINFO_ADDR` (0x1100) directly; with memory protection on (an emulated 68030, 68040 or
   68060) the first read of it is refused (`a read of 0x1100 (the kernel's memory): killed`), so no test with a
   pretend card runs there (the 060 figures of section 14.1 used `tools/kopts.py kernel.bin MMU=OFF`). displayd
   already reads the kernel's copy (`khw`, `SYS_drv DRV_HWINFO`) under protection and accepts `HWFB_TEST`. What is
   missing is a way for a root test tool to put a pretend card into `khw.fb`: *proposed*: a root-only operation (a
   new `DRV_*` or `CON_*` number, claimed in claims.md) that copies a `struct hwfb` with `HWFB_TEST` set into
   `khw.fb` (refused when `khw.fb` already holds a real card, `HWFB_TEST` forced on, the sizes checked as
   `fb_size_ok` does), and the three tools calling it when `prot_full()`; the base stays the display server's own
   allocation as now.
2. **Ctrl+L does not select the address** in either browser (typing appends to the old address); the main session
   has it in the RTG helper's work.
3. **The native browser's TLS waited for the random pool**, not for the crypto: on a fresh test image (no seed file)
   in a headless emulator nothing earns entropy (only real key presses, SLIP frame ends and the floppy's index were
   credited then; a hand on the mouse is too since D126), so every https page failed after zenith-web's 240 s ("TLS: the handshake took too long"); `wget` says
   "waiting for the random pool (type on the keyboard)". The crypto on the emulated 020 (`cryptotest time`): X25519
   3.6 s, Ed25519 verify 8.0 s, ChaCha20-Poly1305 23-30 KB/s. A real install's seed file avoids the wait; the
   browser could say why it waits, and test images that open https pages should write a seed first. With a seed the
   emulated 020's handshakes still failed: the sites closed the connection after 70-135 s ("ended without TLS
   close_notify"), so on a 14 MHz 68020 a whole handshake (key exchange plus the chain's signatures) outlasts the
   servers' own handshake time limits; the emulated 060 fetched aminet.net (254 KB over TLS) in 5 s.
4. **The page's sound under a moving picture** (FS-UAE): sndd ran dry (18-24 gaps in 30 s even on the 060) while
   pieces waited in the viewer's ring: the halves were not refilled in time although data was there. Suspected: the
   sound server is not scheduled often enough while the viewer and the display server draw (its waits are whole 100 Hz
   ticks, section D40); to be measured on a real machine before tuning further.

## The text cursor (2026-12-25, the partner's report)

Firefox leaves the text cursor out of a screenshot, so a field that was clicked showed no sign that it takes keys. The
server (0.1b3) asks the page for the cursor's place with each look (`remote/page.go` `jsCaret`: the character at a point,
halved to the place; the page is not changed) and draws it into the picture, two pixels wide, without blinking. The
protocol is the same: a newer server helps an older Zenith Web. Not found: a field in a frame of another site.
