#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The render server on the PC (DESIGN D119, docs/d119-remote-render.md 10): remote/'s own tests (go test), then
# zenith-render built and run against Firefox with the test pages (remote/testdata) served on a free port, driven by
# its test client (-client: what the Amiga's viewer does, in Go): the first view's picture against Firefox's own
# (ZWR_DUMP), typing reaching the page (its input event sets the title), a scroll sent as a copy and a strip, a link
# followed, the same in mode 1 (a chip screen's 16 pens), a ping before the hello, a wrong token refused. The bytes
# and times are said (the PC's: the Amiga's are tools/render-test.sh's).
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
(cd remote && GOFLAGS=-mod=mod go test ./... >"$T/gotest.log" 2>&1) && pass "go test (codings, frames, scroll)" ||
    { fail "go test"; tail -20 "$T/gotest.log"; }
(cd remote && CGO_ENABLED=0 GOFLAGS=-mod=mod go build -o "$T/zenith-render" .) || { echo "FAIL build"; exit 1; }
read -r P1 P2 < <(python3 -c 'import socket
s=[socket.socket() for _ in range(2)]
[x.bind(("127.0.0.1",0)) for x in s]
print(*[x.getsockname()[1] for x in s])')
python3 -m http.server "$P1" --bind 127.0.0.1 --directory remote/testdata >"$T/http.log" 2>&1 &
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
