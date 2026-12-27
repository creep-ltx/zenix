#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Coverage-guided fuzzing of three readers of outside data that had none (audit 2026-12-24, section 6: the project's
# fuzzers are byte mutators of 150 to 7,000 rounds; the mail reader, the TrueType reader on its own and the picture
# decoders through their reducer were not fuzzed, or only by flipped bytes): clang's libFuzzer with AddressSanitizer
# and UBSan over
#   mail  net/mail: a message parsed, its parts decoded, a reply and a forward drafted and built, HTML to text, UTF-7
#   ttf   display/ttf/ttf.c: a font opened, its metrics, glyphs drawn in one bit and in grey, slanted
#   img   display/img: PNG, JPEG, BMP, ILBM and GIF through the row sink and the box reducer, as /lib/img/NAME does
# each for CF_RUNS runs (default 20000; the audit ran 400,000, 175,000 and 20,500 without a finding) from seeds made
# here. A finding ends the run and its input is kept in OUT. SKIPPED (said) where clang has no libFuzzer.
# usage: tools/cover-fuzz-test.sh [mail] [ttf] [img]      (CF_RUNS=N; CF_OUT=DIR keeps the corpora)
cd "$(dirname "$0")/.." || exit 1
OUT=${CF_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-cover-fuzz.XXXXXX")}; mkdir -p "$OUT"
[ -n "$CF_OUT" ] || trap 'rm -rf "$OUT"' EXIT
RUNS=${CF_RUNS:-20000}
F="-g -O1 -fno-strict-aliasing -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all -w"
echo 'int LLVMFuzzerTestOneInput(const unsigned char *d, unsigned long n) { (void)d; (void)n; return 0; }' > "$OUT/probe.c"
# shellcheck disable=SC2086
if ! command -v clang >/dev/null || ! clang $F -o "$OUT/probe" "$OUT/probe.c" 2>/dev/null; then
    echo "SKIPPED cover-fuzz-test: no clang with libFuzzer on this PC"; exit 0
fi
pass=1
one() {     # NAME MAXLEN SOURCES...: built, seeded (the folder $OUT/seed-NAME), run
    local n=$1 max=$2; shift 2
    # shellcheck disable=SC2086
    if ! clang $F "$@" -o "$OUT/fuzz-$n" 2>"$OUT/$n.build.log"; then echo "FAIL $n: the harness does not build"; head -5 "$OUT/$n.build.log"; pass=0; return; fi
    mkdir -p "$OUT/corp-$n"
    "$OUT/fuzz-$n" -runs="$RUNS" -timeout=60 -rss_limit_mb=1500 -malloc_limit_mb=400 -max_len="$max" \
        -artifact_prefix="$OUT/found-$n-" "$OUT/corp-$n" "$OUT/seed-$n" > "$OUT/$n.log" 2>&1
    local rc=$?
    if [ $rc = 0 ]; then echo "PASS $n: $RUNS runs, coverage-guided, under the sanitizers: $(grep -a -o 'cov: [0-9]*' "$OUT/$n.log" | tail -1 | tr -d :) edges reached, no finding"
    else echo "FAIL $n: a finding (exit $rc): $(ls "$OUT"/found-$n-* 2>/dev/null | head -2 | tr '\n' ' ')"; grep -a 'ERROR\|SUMMARY\|runtime error' "$OUT/$n.log" | head -5; pass=0; fi
}
for p in ${*:-mail ttf img}; do
    mkdir -p "$OUT/seed-$p"
    case $p in
    mail)
        printf 'From: A <a@example.org>\r\nTo: b@example.org\r\nSubject: =?UTF-8?B?aGVq?=\r\nDate: Thu, 24 Dec 2026 10:00:00 +0100\r\nContent-Type: multipart/mixed; boundary="x"\r\n\r\n--x\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\nhej =C3=A5\r\n--x\r\nContent-Type: application/octet-stream; name="a.bin"\r\nContent-Transfer-Encoding: base64\r\nContent-Disposition: attachment; filename="a.bin"\r\n\r\nAAECAwQ=\r\n--x--\r\n' > "$OUT/seed-mail/m1"
        printf 'From: c@example.org\r\nSubject: html\r\nContent-Type: text/html\r\n\r\n<html><body><p>one &amp; <b>two</b><br><a href="http://x/">link</a></p><ul><li>a<li>b</ul></body></html>\r\n' > "$OUT/seed-mail/m2"
        one mail 20000 -DMAIL_HOST -Itools/host -Inet/mail tools/host/fuzz/mail.c net/mail/mime.c net/mail/compose.c net/mail/proto.c user/zenc.c ;;
    ttf)
        for f in display/ttf/*.ttf; do { printf '\001\002'; cat "$f"; } > "$OUT/seed-ttf/$(basename "$f")"; done
        one ttf 400000 -Idisplay/ttf -Iuser tools/host/fuzz/ttf.c display/ttf/ttf.c ;;
    img)
        python3 - "$OUT/seed-img" <<'PYEOF'
import io, sys
from PIL import Image
d = sys.argv[1]
im = Image.new("RGB", (40, 30))
for y in range(30):
    for x in range(40):
        im.putpixel((x, y), (x * 6, y * 8, (x ^ y) * 5))
for k, (fmt, kw) in enumerate((("PNG", {}), ("JPEG", {"quality": 80}), ("BMP", {}), (None, {}), ("GIF", {}))):
    if not fmt: continue
    b = io.BytesIO(); (im.convert("P") if fmt == "GIF" else im).save(b, fmt, **kw)
    open("%s/s%d" % (d, k), "wb").write(bytes([k]) + b.getvalue())
b = io.BytesIO(); im.convert("RGBA").save(b, "PNG"); open(d + "/s5", "wb").write(bytes([0]) + b.getvalue())
PYEOF
        # (-fwrapv as the Makefile builds jpeg.c: a damaged stream's sums wrap, defined, and give wrong pixels only)
        one img 30000 -fwrapv -Idisplay/img -Idisplay/show -Itools/host/ztools -Iuser -Iuser/miniz tools/host/fuzz/img.c display/img/png.c user/zcrc.c \
            display/img/jpeg.c display/img/bmp.c display/img/pic.c display/img/imgscale.c display/img/imgrows.c user/miniz/miniz_tinfl.c ;;
    *) echo "FAIL no part $p"; pass=0 ;;
    esac
done
exit $((1 - pass))
