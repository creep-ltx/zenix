#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The render server on the PC (DESIGN D119, docs/d119-remote-render.md 10): remote/'s own tests (go test), then
# zenith-render built and run against Firefox with the test pages (remote/testdata) served on a free port, driven by
# its test client (-client: what the Amiga's viewer does, in Go): the first view's picture against Firefox's own
# (ZWR_DUMP), typing reaching the page (its input event sets the title), a scroll sent as a copy and a strip, a link
# followed, the same in mode 1 (a chip screen's 16 pens), a ping before the hello, a wrong token refused. The bytes
# and times are said (the PC's: the Amiga's are tools/render-test.sh's).
# (D124, docs/d124-remote-full.md 12) Sealed sessions (private and all), a 2 MB download and a slow one followed while
# Firefox writes it (bytes compared), a file sent to a page's file field and one dropped on it, the clipboard both
# ways, keys pressed and released, the demo page's pictures a second at scale 1 and 2 (exactly what the server says
# the client shows), and the page's sound (a 440 Hz tone, 8-bit and ADPCM) where PulseAudio or PipeWire runs.
# usage: tools/render-host-test.sh   (needs Go and Firefox)
cd "$(dirname "$0")/.." || exit 1
command -v go >/dev/null || { echo "SKIP render-host-test: no Go"; exit 0; }
command -v firefox >/dev/null || command -v firefox-esr >/dev/null || { echo "SKIP render-host-test: no Firefox"; exit 0; }
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-render.XXXXXX")
cleanup() { [ -n "$SP" ] && kill "$SP" 2>/dev/null; [ -n "$HP" ] && kill "$HP" 2>/dev/null; wait 2>/dev/null
            for _ in 1 2 3 4 5; do rm -rf "$T" 2>/dev/null && break; sleep 1; done; }   # (Firefox ends after the server)
trap cleanup EXIT
fails=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; fails=$((fails + 1)); }
(cd remote && GOPROXY=off GOTOOLCHAIN=local GOFLAGS=-mod=mod go test ./... >"$T/gotest.log" 2>&1) && pass "go test (codings, frames, scroll)" ||
    { fail "go test"; tail -20 "$T/gotest.log"; }
(cd remote && CGO_ENABLED=0 GOPROXY=off GOTOOLCHAIN=local GOFLAGS=-mod=mod go build -o "$T/zenith-render" .) || { echo "FAIL build"; exit 1; }
read -r P1 P2 < <(python3 -c 'import socket
s=[socket.socket() for _ in range(2)]
[x.bind(("127.0.0.1",0)) for x in s]
print(*[x.getsockname()[1] for x in s])')
mkdir -p "$T/www" "$T/save"; cp remote/testdata/* "$T/www/"; head -c 2000000 /dev/urandom > "$T/www/big.bin"
printf 'D124 upload test\n' > "$T/up.txt"
python3 tools/render-www.py "$P1" "$T/www" >"$T/http.log" 2>&1 &
HP=$!
mkdir -p "$T/data" "$T/dump"
ZWR_DUMP="$T/dump" "$T/zenith-render" -listen "127.0.0.1:$P2" -data "$T/data" -v >"$T/server.log" 2>&1 &
SP=$!
for _ in $(seq 50); do "$T/zenith-render" -ping "127.0.0.1:$P2" >"$T/ping.txt" 2>&1 && break; sleep 0.2; done
grep -q "round trip" "$T/ping.txt" && pass "a ping before the hello ($(sed 's/.*round trip //' "$T/ping.txt"))" ||
    fail "ping: $(cat "$T/ping.txt")"
TOK=$(cat "$T/data/token")
PAGE="http://127.0.0.1:$P1/index.html"
ZENITH_RENDER_TOKEN=$TOK timeout 120 "$T/zenith-render" -client "127.0.0.1:$P2" -json -size 640x400 \
    -ref "$T/dump/session1-last.png" -o "$T/view.png" \
    -script "type 0 hello zenix;scroll 300;scroll -120;scroll -1000;clicklink second.html" "$PAGE" >"$T/c1.json" 2>"$T/c1.err"
ZENITH_RENDER_TOKEN=$TOK timeout 120 "$T/zenith-render" -client "127.0.0.1:$P2" -json -size 640x256 -pens 16 \
    -ref "$T/dump/session2-last.png" "$PAGE" >"$T/c2.json" 2>"$T/c2.err"
ZENITH_RENDER_TOKEN=$TOK timeout 120 "$T/zenith-render" -client "127.0.0.1:$P2" -json -size 648x436 \
    -ref "$T/dump/session3-last.png" -script "wait 3000;scroll 200;wait 2000" "http://127.0.0.1:$P1/second.html" >"$T/c4.json" 2>"$T/c4.err"
FILES="http://127.0.0.1:$P1/files.html"
ZENITH_RENDER_TOKEN=$TOK timeout 150 "$T/zenith-render" -client "127.0.0.1:$P2" -json -size 648x436 -seal private \
    -save "$T/save" -upload "$T/up.txt" -ref "$T/dump/session4-last.png" -script "copy;clickfield 0;paste hello zenix;click 500 200;keys a b 0x10006;\
clicklink big.bin;dlwait 1;clicklink slow.bin;dlwait 2;click 40 122;wait 2000;drop 150 200;wait 2000" "$FILES" \
    >"$T/c5.json" 2>"$T/c5.err"
for sc in 1 2; do
    ZENITH_RENDER_TOKEN=$TOK timeout 60 "$T/zenith-render" -client "127.0.0.1:$P2" -json -size 648x436 -seal all -rate 25 \
        -moving -scale $sc -listen-sound 1 -ref "$T/dump/session$((4 + sc))-last.png" -script "wait 8000" \
        "http://127.0.0.1:$P1/demo.html" >"$T/c6-$sc.json" 2>"$T/c6-$sc.err"
done
for c in 1 2; do
    ZENITH_RENDER_TOKEN=$TOK timeout 60 "$T/zenith-render" -client "127.0.0.1:$P2" -json -size 320x200 -moving \
        -listen-sound $c -script "wait 3000" "http://127.0.0.1:$P1/tone.html" >"$T/c7-$c.json" 2>"$T/c7-$c.err"
done
for n in 0 1 2 3 4 5 6 7; do    # (the text cursor: Firefox leaves it out of a screenshot, the server draws it)
    ZENITH_RENDER_TOKEN=$TOK timeout 60 "$T/zenith-render" -client "127.0.0.1:$P2" -size 300x420 -o "$T/caret$n.png" \
        "http://127.0.0.1:$P1/caret.html?$n" >"$T/caret$n.txt" 2>&1
done
python3 - "$T" <<'PYEOF' && pass "the text cursor: at its character in seven kinds of field, none in a read-only one" || fail "the text cursor"
import sys
from PIL import Image, ImageChops
im = [Image.open("%s/caret%d.png" % (sys.argv[1], n)).convert("RGB") for n in range(8)]
box = [ImageChops.difference(im[n], im[7]).getbbox() for n in range(7)]
print("  " + " ".join(str(b) for b in box))
ok = all(b and b[2] - b[0] <= 2 and 14 <= b[3] - b[1] <= 26 for b in box)
ok = ok and all(box[n][1] < box[n + 1][1] for n in range(6))    # (each in its own field, down the page)
ok = ok and abs(box[1][0] - 144) <= 2                            # (an empty centred field: its middle)
sys.exit(0 if ok else 1)
PYEOF
ZENITH_RENDER_TOKEN=wrong timeout 30 "$T/zenith-render" -client "127.0.0.1:$P2" "$PAGE" >"$T/c3.txt" 2>&1
grep -q "refused: the token is wrong" "$T/c3.txt" && pass "a wrong token refused" || fail "wrong token: $(cat "$T/c3.txt")"
python3 - "$T" <<'EOF' || fails=$((fails + 1))
import json, sys
t = sys.argv[1]
bad = 0
def check(ok, what):
    global bad
    print(("PASS " if ok else "FAIL ") + what)
    bad += 0 if ok else 1
try:
    a = json.load(open(t + "/c1.json"))
except Exception as e:
    check(False, "the client's figures (%s): %s" % (e, open(t + "/c1.err").read()[-300:]))
    sys.exit(1)
check(a["first_frames"] >= 1 and a["title"] == "Render test", "the first view (%d bytes in %d frames, %d ms)" %
      (a["first_bytes"], a["first_frames"], a["first_ms"]))
st = {s["step"].split()[0]: s for s in a["steps"]}
ty = st.get("type", {})
check("hello zenix" in ty.get("fields", []), "the field's value set (%d bytes back)" % ty.get("bytes", -1))
sc = st.get("scroll", {})
check(sc.get("frames", 0) >= 1, "a scroll sent a frame (%d bytes, the first after %d ms)" % (sc.get("bytes", -1), sc.get("first_frame_ms", -1)))
check(a["copies"] >= 2, "scrolls sent as copies (%d)" % a["copies"])
cl = st.get("clicklink", {})
check(cl.get("url_changed") and cl.get("url", "").endswith("/second.html"), "a click followed the link (%s)" % cl.get("url"))
check(not a["errors"], "no errors (%s)" % a["errors"])
check(a.get("shown_tiles", 1) == 0, "the client's picture is exactly what the server says it shows (%s pixels off)" %
      a.get("shown_bad"))
check(a.get("ref_tiles", 1) == 0, "the client's picture is Firefox's within the palette's rounding (%s pixels off)" %
      a.get("ref_bad"))
try:
    b = json.load(open(t + "/c2.json"))
    check(b["first_frames"] >= 1 and b.get("shown_tiles", 1) == 0,
          "mode 1, 16 pens: %d bytes; exactly what the server says it shows (%s off)" % (b["first_bytes"], b.get("shown_bad")))
except Exception as e:
    check(False, "mode 1: %s %s" % (e, open(t + "/c2.err").read()[-300:]))
try:
    d = json.load(open(t + "/c4.json"))
    check(d["frames"] >= 3 and d.get("shown_tiles", 1) == 0 and d.get("ref_tiles", 1) == 0,
          "a dialog fading in over a dimmed page, then a scroll: %d frames, no stale tile (%s / %s pixels off)" %
          (d["frames"], d.get("shown_bad"), d.get("ref_bad")))
except Exception as e:
    check(False, "the fading dialog: %s %s" % (e, open(t + "/c4.err").read()[-300:]))
# (D124)
try:
    f = json.load(open(t + "/c5.json"))
    st = {s["step"].split()[0]: s for s in f["steps"]}
    check(f["sealed"] == 1, "a session sealed (private: the pictures and sound in the clear)")
    check(st.get("copy", {}).get("clip") == "Copy this sentence to the Amiga.", "the page's selection copied (%r)" %
          st.get("copy", {}).get("clip"))
    check(st.get("paste", {}).get("title") == "pasted:hello zenix", "text pasted into the page's text area (%r)" %
          st.get("paste", {}).get("title"))
    check(st.get("keys", {}).get("title") == "keys:a b ArrowUp", "keys pressed and released reached the page (%r)" %
          st.get("keys", {}).get("title"))
    dl = {d["name"]: d for d in f["downloads"]}
    same = lambda n: open(t + "/www/" + n, "rb").read() == open(t + "/save/" + n, "rb").read()
    check(dl.get("big.bin", {}).get("code") == 0 and same("big.bin"), "a 2 MB download streamed, its bytes the same")
    slow = open(t + "/save/slow.bin", "rb").read() if dl.get("slow.bin") else b""
    check(dl.get("slow.bin", {}).get("code") == 0 and slow == bytes((i * 7 + (i >> 8)) & 255 for i in range(1 << 20)),
          "a slow download followed while Firefox wrote it, its bytes the same")
    up = open(t + "/up.txt", "rb").read()
    h = 0
    for v in up:
        h = (h * 31 + v) & 0xFFFFFFFF
    click = [s for s in f["steps"] if s["step"].startswith("click 40")]
    check(f["asks"] == 1 and click and click[0]["title"] == "file:up.txt:%d:%d" % (len(up), h),
          "a file sent to the page's file field (%r)" % (click[0]["title"] if click else None))
    check(st.get("drop", {}).get("title") == "drop:up.txt:%d" % len(up), "a file dropped on the page (%r)" %
          st.get("drop", {}).get("title"))
    # (the background and the text exact: before D124's palette fix, 13,705 pixels of this page were a shade off; what
    # is left is a few anti-aliased edges of a rectangle of more than 256 colours)
    check(f.get("ref_off2", 99999) < 1000 and f.get("shown_tiles", 1) == 0,
          "the files page Firefox's own picture but for a few edges (%s pixels off by more than 2 levels)" % f.get("ref_off2"))
except Exception as e:
    check(False, "the files page: %s %s" % (e, open(t + "/c5.err").read()[-300:]))
for sc in (1, 2):
    try:
        d = json.load(open(t + "/c6-%d.json" % sc))
        # (a moving page: the client's last frame against what the server says it shows after that frame; Firefox's
        # own last picture is already a newer one)
        check(d["sealed"] == 2 and d["scale"] == sc and d.get("shown_tiles", 1) == 0 and d.get("frames_per_s", 0) >= 5,
              "the demo sealed whole at scale %d: %.1f pictures a second on the PC, %d bytes a picture, exactly what the "
              "server says it shows (%s / %s off)" % (sc, d.get("frames_per_s", 0), d["frame_bytes"][-1] if
                                                      d["frame_bytes"] else 0, d.get("shown_bad"), d.get("ref_bad")))
    except Exception as e:
        check(False, "the demo at scale %d: %s %s" % (sc, e, open(t + "/c6-%d.err" % sc).read()[-300:]))
for c, name in ((1, "8-bit"), (2, "IMA ADPCM")):
    try:
        d = json.load(open(t + "/c7-%d.json" % c))
        if d["sound"] == 2:
            print("SKIP the sound (%s): %s" % (name, d["sound_why"]))
            continue
        check(d["sound"] == 1 and d["sound_pieces"] > 40 and abs(d["tone_hz"] - 440) < 15,
              "the page's 440 Hz tone captured, %s: %d pieces, %.0f Hz" % (name, d["sound_pieces"], d["tone_hz"]))
    except Exception as e:
        check(False, "the sound (%s): %s %s" % (name, e, open(t + "/c7-%d.err" % c).read()[-300:]))
log = open(t + "/server.log").read()
check("Firefox started" in log, "Firefox started by the server")
check("wrong token" in log, "the wrong token said in the server's log")
sys.exit(1 if bad else 0)
EOF
if [ "$fails" != 0 ]; then
    echo "--- server log:"; tail -30 "$T/server.log"
    echo "render-host-test: FAIL"; exit 1
fi
echo "render-host-test: ok"
