#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Zenith Player and ZMV (DESIGN D78, docs/d78-media.md 10) in FS-UAE through the cage rig: an A1200 (68EC020) with 8 MB
# of fast RAM and FS-UAE's A2065 (slirp), Zenith installed as its package gives it (tools/zenith-install.sh), a
# pretend card of 800 x 600 (the smallest screen Zenith's layouts are made for; 8 MB has room for its session). Films
# made here (ffmpeg's test pictures and a tone, tools/zmconv; nothing third-party):
#  - zenith-player -B: every frame of a small and a medium film decoded by the assembler decoder and by the C one;
#    each frame's CRC-32 and the sound's must be zmconv's own (the PC's reconstruction); the time a frame said (an
#    emulated 68020's figure, not a hardware claim); a damaged film refused frame by frame without a fault
#  - in Zenith's session: DPY_PIXELS' kept picture and its straight path onto the card checked pixel by pixel on the
#    pretend card (ztgallery pixcheck: changed blocks, a window over it, the program's own drawing over it, another
#    palette, the pointer over it, doubled; D113: pix32check, the 32-bit form stretched, clipped and blended, bad
#    requests refused; after the session pixplanar, DPY_PIXELS on the chipset's screen read back); a small film played undisturbed (-v: every frame decoded, most shown, no
#    gap in its sound on this emulated 68020), screenshots of its last picture at 1x and 2x; the same film from an HTTP server on the PC
#    (tools/host/http-test-server.py through slirp) played and seeked back (a new connection asking a Range), and
#    through /norange/ (the server ignores ranges: read again up to the place); a WAV (sndd's state read while it
#    plays: a PCM stream on channels 0/1); a damaged and a cut film played
#    on; at the end the film in full screen (-f), left with Esc (the keys back to the window: q quits)
#  - fast RAM free between the runs (free), said
# ZP_QUICK=1: the -B part skipped; ZP_SCRIPT=FILE: another session script (@PORT@ the HTTP server's port);
# ZP_FB=WxH: the pretend card's size (800x600).
# Screenshots: OUT/zp-*.png, copied to ZT_SHOTS as zplay-*.png when set.
# usage: tools/player-test.sh   (ZENIX_SERIAL, ZENIX_OUT as the other tests)
cd "$(dirname "$0")/.." || exit 1
# In tools/check.sh's STOCK list: the stream's rate and the script's waits run in emulated seconds, the HTTP server and
# slirp in the PC's. Run by itself with ZENIX_FAST=1 it keeps stock speed too, as check.sh runs it (as zpkg-emu-test
# does): in warp mode the 14 emulated seconds after the no-ranges stream's seek were 1-2 of the PC's, and the stream
# showed under 5 frames (2026-12-19/20; at stock speed 98)
why=$(tools/check.sh --stock-reason player-test)
if [ "${ZENIX_FAST:-0}" != 0 ] && [ -n "$why" ]; then echo "player-test: at stock speed, not in warp mode: $why"; export ZENIX_FAST=0; fi
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zp-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-zplay.XXXXXX")}; mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
B=$OUT/build
FB=${ZP_FB:-800x600}; FBW=${FB%x*}; FBH=${FB#*x}    # (ZP_FB=1024x640: the session on a larger pretend card)
SRV=
cleanup() { [ -n "$SRV" ] && kill "$SRV" 2>/dev/null; [ -n "$ZT_KEEP" ] || rm -rf "$B"; }
trap cleanup EXIT
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS player-test: $1"; else echo "FAIL player-test: $1"; pass=0; fi; }
for t in ffmpeg ffprobe; do command -v $t >/dev/null || { echo "FAIL player-test: $t is missing"; exit 1; }; done
tools/seed-make.sh -s BUILD="$B" DIWV=0x38 "$B/zenix.adf" "$B/zenix.hdf" "$B/displayd-zenith.zx" "$B/ztgallery.zx" \
    "$B/zenith.zx" "$B/zenith-player.zx" >"$OUT/build.log" 2>&1 ||
    { echo "FAIL build:"; grep -v 'RWX permissions' "$OUT/build.log" | tail -15; exit 1; }
tools/zenith-install.sh "$B/zenix.hdf" "$B" || { echo "FAIL zenith-install"; exit 1; }
e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 96M >"$OUT/resize.log" 2>&1 ||
    { echo "FAIL the image could not be grown"; exit 1; }
# ---- the films
D=$OUT/data W=$OUT/www; rm -rf "$D" "$W"; mkdir -p "$D" "$W"
ff() { ffmpeg -v error -nostdin -y "$@" || { echo "FAIL player-test: ffmpeg"; exit 1; }; }
ff -f lavfi -i testsrc2=size=640x360:rate=25:duration=10 -f lavfi -i "sine=frequency=440:duration=10:sample_rate=44100" \
   -shortest -c:v ffv1 -c:a pcm_s16le "$OUT/film.mkv"
ff -f lavfi -i "sine=frequency=660:duration=10:sample_rate=22050" -ac 1 -c:a pcm_s16le "$D/t.wav"
python3 -B tools/zmconv -p medium -k 2 --sums "$OUT/m.sums" "$OUT/film.mkv" "$D/m.zmv" 2>"$OUT/zmconv.log" &&
python3 -B tools/zmconv -p small --sums "$OUT/s.sums" "$OUT/film.mkv" "$D/s.zmv" 2>>"$OUT/zmconv.log" ||
    { echo "FAIL player-test: zmconv"; tail -3 "$OUT/zmconv.log"; exit 1; }
python3 - "$D/s.zmv" "$D/bad.zmv" "$D/cut.zmv" <<'PY' || { echo "FAIL player-test: the damaged films"; exit 1; }
import struct, sys
f = bytearray(open(sys.argv[1], "rb").read())
off = struct.unpack(">I", f[40:44])[0]
vids = []
while off + 8 <= len(f):
    tag, ln = f[off:off + 4], struct.unpack(">I", f[off + 4:off + 8])[0]
    if tag == b"VID ":
        vids.append((off, ln))
    off += 8 + ln + (ln & 1)
bad = bytearray(f)
for o, ln in vids[10:40:6]:                 # codes changed in some frames: refused, then the next keyframe
    for k in range(16, min(ln, 400), 37):
        bad[o + 8 + k] ^= 0x5A
open(sys.argv[2], "wb").write(bad)
open(sys.argv[3], "wb").write(f[: len(f) * 3 // 5])     # cut short in the middle of a packet
PY
cp "$D/s.zmv" "$W/s.zmv"
# ---- the HTTP server (127.0.0.1 on the PC: 10.0.2.2 for the emulated machine's slirp)
python3 -I tools/host/http-test-server.py "$W" "$OUT/port" > "$OUT/http.log" 2>&1 &
SRV=$!
for _ in $(seq 50); do [ -s "$OUT/port" ] && break; sleep 0.1; done
PORT=$(cat "$OUT/port" 2>/dev/null)
[ -n "$PORT" ] || { echo "FAIL player-test: the HTTP server did not start"; exit 1; }
# ---- the session's script (ztgallery: sleep in ticks; keys raw: Space 0x40, x 0x32, f 0x23, Esc 0x45, q 0x10,
# Left 0x4F)
cat > "$D/s.txt" <<EOS
session
sleep 1500
pixcheck
pix32check
run /bin/zenith-player -v -at 10 40 /root/zp/s.zmv
sleep 1300
dump /root/zp/d-play.raw
key 0x32
sleep 100
dump /root/zp/d-2x.raw
key 0x10
sleep 300
run /bin/zenith-player -v -at 10 40 http://10.0.2.2:$PORT/s.zmv
sleep 700
key 0x4F
sleep 300
dump /root/zp/d-http.raw
sleep 1000
key 0x10
sleep 300
run /bin/zenith-player -v -at 10 40 http://10.0.2.2:$PORT/norange/s.zmv
sleep 700
key 0x4F
sleep 1400
key 0x10
sleep 300
run /bin/sh /root/zp/fr.sh
run /bin/zenith-player -v -at 10 40 /root/zp/t.wav
sleep 200
run /bin/sh /root/zp/st.sh
sleep 1100
dump /root/zp/d-wav.raw
key 0x10
sleep 300
run /bin/zenith-player -v -at 10 40 /root/zp/bad.zmv
sleep 1300
key 0x10
sleep 300
run /bin/zenith-player -v -at 10 40 /root/zp/cut.zmv
sleep 1000
key 0x10
sleep 300
run /bin/sh /root/zp/fr.sh
run /bin/zenith-player -v -f /root/zp/s.zmv
sleep 300
dump /root/zp/d-full.raw
key 0x45
sleep 200
key 0x10
sleep 300
run /bin/sh /root/zp/fr.sh
sleep 50
endall
quit
EOS
[ -n "$ZP_SCRIPT" ] && sed "s/@PORT@/$PORT/g" "$ZP_SCRIPT" > "$D/s.txt"     # (by hand: another session script)
cat > "$D/st.sh" <<'EOF3'
for i in 1 2 3 4 5 6 7 8 9 10; do
    play -S > /root/zp/snd.txt
    grep -q '1 stream' /root/zp/snd.txt && grep -q '^ch0: on' /root/zp/snd.txt && break
    sleep 1
done
EOF3
printf 'free >> /root/zp/free.txt\n' > "$D/fr.sh"
printf 'auto eth0\niface eth0 inet dhcp\n    driver a2065\n' > "$D/interfaces"
printf 'sleep 300\npixplanar\nquit\n' > "$D/planar.txt"     # (D113: DPY_PIXELS on the chipset's screen)
cat > "$D/setup.sh" <<'EOF2'
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
    ifconfig eth0 2>/dev/null | grep -q 'lease [0-9]' && break
    sleep 1
done
echo setup-done
EOF2
{
    echo "mkdir /root/zp"; echo "mkdir /etc/network"
    for f in s.txt planar.txt st.sh fr.sh setup.sh m.zmv s.zmv bad.zmv cut.zmv t.wav; do echo "write $D/$f /root/zp/$f"; done
    echo "rm /etc/network/interfaces"; echo "write $D/interfaces /etc/network/interfaces"
    echo "rm /bin/ztgallery"; echo "write $B/ztgallery.zx /bin/ztgallery"; echo "sif /bin/ztgallery mode 0100755"
    echo "rm /bin/zenith-player"; echo "write $B/zenith-player.zx /bin/zenith-player"
    echo "sif /bin/zenith-player mode 0100755"
    echo "mkdir /usr/share/zenith"; echo "mkdir /usr/share/zenith/apps"
    echo "rm /usr/share/zenith/apps/player.app"; echo "write display/zplayer/player.app /usr/share/zenith/apps/player.app"
} > "$OUT/debugfs.cmd"
debugfs -w -f "$OUT/debugfs.cmd" "$B/zenix.hdf" >"$OUT/debugfs.log" 2>&1
mark() { echo "send $2; echo k$1-\$((40+2))-x\\r"; echo "wait k$1-42-x ${3:-300}"; }
{
    echo "wait zenix:/# 150"; echo "sleep 2"
    echo 'send sh /root/zp/setup.sh\r'; echo "wait setup-done 120"
    [ -n "$ZP_QUICK" ] || {
    mark 1 "zenith-player -B /root/zp/m.zmv > /root/zp/b-m.txt; tail -1 /root/zp/b-m.txt" 900
    mark 2 "zenith-player -B -c /root/zp/m.zmv > /root/zp/c-m.txt; tail -1 /root/zp/c-m.txt" 900
    mark 3 "zenith-player -B /root/zp/s.zmv > /root/zp/b-s.txt; tail -1 /root/zp/b-s.txt" 900
    mark 4 "zenith-player -B /root/zp/bad.zmv > /root/zp/b-bad.txt; echo bad-\$?-x; grep -c refused /root/zp/b-bad.txt"
    mark 5 "zenith-player -K | head -3; zenith-player -Q; echo usage-\$?-x"; }
    echo "send /bin/ztgallery -fb ${FBW}x${FBH}x4 -s /root/zp/s.txt; echo gal-\$((40+2))-x\\r"
    echo "wait gal-42-x ${ZP_WAIT:-2400}"
    # (D113: last, the chipset's screen: the session's programs ended (endall), its server ends with its last client;
    # run first, its chip bitmaps moved the later films' memory from fast to chip RAM, too little fast for the last)
    echo "sleep 5"; echo "send /bin/ztgallery /root/zp/planar.txt; echo pl-\$((40+2))-x\\r"; echo "wait pl-42-x 600"
    echo "sleep 2"; echo "shot end"
} > "$OUT/zp-script.txt"
sed '/^\[fs-uae\]/a network_card = a2065' fsuae/a1200-020-fast.fs-uae > "$OUT/a2065.fs-uae"
ZENIX_FSUAE_SET="fast_memory=8192" ZENIX_BUILD="$B" python3 tools/fsuae_conf.py "$OUT/a2065.fs-uae" "$OUT/zp.fs-uae" ||
    { echo "FAIL player-test: the emulator's configuration"; exit 1; }
ZOOMOUT=0 SHOT_LIMIT=3000 timeout -k 20 3100 python3 tools/shot.py "$OUT/zp.fs-uae" "$OUT/zp-script.txt" "$OUT/zp" \
    >"$OUT/shot.log" 2>&1
kill "$SRV" 2>/dev/null; SRV=
LA=$OUT/zp-serial-all.txt; tr -d '\r' < "$OUT/zp.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$LA"
for f in b-m c-m b-s b-bad snd free; do debugfs -R "dump /root/zp/$f.txt $OUT/$f.txt" "$B/zenix.hdf" >/dev/null 2>&1; done
for f in play 2x full http wav; do
    debugfs -R "dump /root/zp/d-$f.raw $OUT/d-$f.raw" "$B/zenix.hdf" >/dev/null 2>&1
    [ -s "$OUT/d-$f.raw" ] && python3 tools/ztmodel.py png "$OUT/d-$f.raw" $FBW $FBH 4 "$OUT/zp-$f.png" >/dev/null 2>&1
done
grep -a 'fast RAM free' "$OUT/free.txt" 2>/dev/null | sed 's/^/  between the runs: /'
grep -a 'zenith-player: \|ztgallery: run\|bad-[0-9]*-x\|usage-[0-9]*-x' "$LA" | grep -v '^send\|echo ' | sed 's/^/  /' | head -60
# ---- the checks
sums_ok() {     # the 68k's frame and sound sums against zmconv's
    [ -s "$1" ] && diff <(grep -v 'bench:' "$1") "$2" > /dev/null
}
sums_ok "$OUT/b-m.txt" "$OUT/m.sums"; got=$?; check "the assembler decoder gives zmconv's frames and sound (medium, $(grep -vc 'audio\|bench' "$OUT/m.sums") frames)" $got
sums_ok "$OUT/c-m.txt" "$OUT/m.sums"; check "the C decoder on the 68k gives the same" $?
sums_ok "$OUT/b-s.txt" "$OUT/s.sums"; check "the assembler decoder gives zmconv's frames and sound (small)" $?
for f in b-m c-m b-s; do grep -a 'bench:' "$OUT/$f.txt" | sed "s/^/  $f: /"; done
r=1; grep -aq '^bad-0-x' "$LA" && [ "$(grep -c refused "$OUT/b-bad.txt" 2>/dev/null)" -ge 1 ] && r=0
check "a damaged film: frames refused, no fault ($(grep -c refused "$OUT/b-bad.txt" 2>/dev/null) refused)" $r
r=1; grep -aq '^usage-2-x' "$LA" && grep -aq '^<Space> play-pause' "$LA" && r=0; check "-K prints the keys, a bad option exits 2" $r
zp=$(grep -a '^zenith-player: ' "$LA")
stats=$(echo "$zp" | grep 'shown [0-9]')
s1=$(echo "$stats" | sed -n 1p); s2=$(echo "$stats" | sed -n 2p); s3=$(echo "$stats" | sed -n 3p)
s4=$(echo "$stats" | sed -n 4p); s5=$(echo "$stats" | sed -n 5p); s6=$(echo "$stats" | sed -n 6p)
n() { echo "$1" | sed -n "s/.*$2 \([0-9]*\).*/\1/p"; }
pc=$(grep -a 'ztgallery: pixcheck [0-9]' "$LA" | tail -1)
r=1; echo "$pc" | grep -q 'pixcheck 9 steps, [1-9][0-9]* pixels, 0 wrong' && r=0
check "DPY_PIXELS drew only what changed, right on the card every time (${pc#ztgallery: })" $r
p32=$(grep -a 'ztgallery: pix32check [0-9]' "$LA" | tail -1)
r=1; echo "$p32" | grep -q 'pix32check 6 steps, [1-9][0-9]* pixels, 0 wrong, 9 of 9 refused' && r=0
check "DPY_PIXELS' PIXF_ARGB32 (D113) and the card formats (D137): a picture stretched, clipped and blended right on the card, bad requests refused (${p32#ztgallery: })" $r
ppl=$(grep -a 'ztgallery: pixplanar [0-9]' "$LA" | tail -1)
r=1; echo "$ppl" | grep -q 'pixplanar 3 steps, [1-9][0-9]* pixels, 0 wrong' && r=0
check "DPY_PIXELS on the chipset's screen (D113: the pens, the CPU's planes, the blitter): 8-bit doubled, 32-bit stretched and clipped, every pixel right (${ppl#ztgallery: })" $r
r=1; [ "$(n "$s1" shown)" -ge 50 ] 2>/dev/null && [ $(($(n "$s1" shown) + $(n "$s1" dropped) + $(n "$s1" skipped))) = 125 ] &&
    [ "$(n "$s1" refused)" = 0 ] && r=0     # (2026-12-17: 80-90 shown; 25 before D78 12.5)
check "the local film played: all 125 frames, $(n "$s1" shown) shown (at least 50), $(n "$s1" dropped) dropped (an emulated 68020), none refused" $r
r=1; echo "$zp" | grep -q 'sound stream at 0 ms: 11025 Hz x1, sndd plays 11' && r=0; check "its sound stream opened at 11025 Hz" $r
u=$(n "$s1" underruns); r=1; [ "${u:-99}" = 0 ] && r=0     # (D78 12.5: none since the player writes sndd's own half; 10-25 before)
check "the sound kept up while the film played at 1x ($u gaps (sndd's underruns) in 10 s, none allowed)" $r
sed -n 's/^/  /p' "$OUT/snd.txt" 2>/dev/null | grep -v 'ch[23]:'
r=1; grep -q '1 stream(s)' "$OUT/snd.txt" 2>/dev/null && grep -q '^ch0: on' "$OUT/snd.txt" && r=0
check "sndd played the WAV on channels 0/1 while it ran ($(head -1 "$OUT/snd.txt" 2>/dev/null | cut -c1-60))" $r
r=1; [ "$(n "$s2" shown)" -ge 5 ] 2>/dev/null && [ "$(n "$s2" refused)" = 0 ] && r=0
check "the HTTP stream played: $(n "$s2" shown) frames shown" $r
c=$(wc -l < "$OUT/port.conns" 2>/dev/null)
r=1; [ "${c:-0}" -ge 4 ] && r=0; check "the seeks in the streams asked the server again ($c connections)" $r
r=1; [ "$(n "$s3" shown)" -ge 5 ] 2>/dev/null && r=0; check "a server without ranges: played, the seek read up to the place" $r
r=1; echo "$zp" | grep -q 't.wav opened' && echo "$zp" | grep -q 'sound stream at 0 ms: 22050 Hz x1' && [ -n "$s4" ] && r=0
check "a WAV file played" $r
r=1; [ "$(n "$s5" refused)" -ge 1 ] 2>/dev/null && [ "$(n "$s5" shown)" -ge 5 ] && r=0
check "the damaged film: $(n "$s5" refused) frames refused, $(n "$s5" shown) shown, the player went on" $r
r=1; [ -n "$s6" ] && r=0; check "the cut film: played to its end, the player went on" $r
r=1; FBW=$FBW FBH=$FBH python3 - "$OUT/d-play.raw" "$OUT/d-2x.raw" "$OUT/d-full.raw" "$OUT/d-http.raw" <<'PY' && r=0
import os, sys
def most(path):        # the most colours in a 64 x 64 tile: the theme's parts and text have few, the film many
    W, H = int(os.environ["FBW"]), int(os.environ["FBH"])
    if not os.path.exists(path) or os.path.getsize(path) < W * H * 4:
        return 0
    d = open(path, "rb").read()
    best = 0
    for ty in range(0, H - 64, 32):
        for tx in range(0, W - 64, 32):
            c = {d[((ty + y) * W + tx + x) * 4:((ty + y) * W + tx + x) * 4 + 4] for y in range(0, 64, 2) for x in range(0, 64, 2)}
            best = max(best, len(c))
    return best
n = [most(p) for p in sys.argv[1:]]
print("  the most colours in a 64 x 64 tile: playing %d, doubled %d, full screen %d, the stream %d" % tuple(n))
sys.exit(0 if min(n[0], n[1], n[3]) > 100 and n[2] > 40 else 1)     # (full screen: 4x, a tile is 16 x 16 pixels)
PY
check "the frames reached the card (1x, 2x, full screen, the stream)" $r
e2fsck -fn "$B/zenix.hdf" > "$OUT/e2fsck.log" 2>&1; check "the host's e2fsck finds the root clean" $?
if [ -n "$ZT_SHOTS" ]; then
    mkdir -p "$ZT_SHOTS"
    for f in "$OUT"/zp-*.png; do [ -s "$f" ] && cp "$f" "$ZT_SHOTS/zplay-$(basename "$f" .png | sed 's/^zp-//').png"; done
fi
[ $pass = 1 ]
