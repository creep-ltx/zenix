#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ZMV, Zenith Player's video format (DESIGN D78, docs/d78-media.md 10), on the PC: tools/zmconv turns generated films
# (ffmpeg's test pictures and tones; nothing third-party) into ZMV at each preset and sound codec; user/zmv.c, built
# with AddressSanitizer and UBSan (tools/zmv-host-test.c), reads every file and must give each frame's CRC-32 and the
# sound's exactly as the converter's own reconstruction; hostile headers, packets and codes are refused, and
# mutated copies of the files never fault. Needs ffmpeg, ffprobe and numpy.
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d "${TMPDIR:-/tmp}/zenix-zmv-host.XXXXXX")
trap 'rm -rf "$T"' EXIT
for t in ffmpeg ffprobe; do command -v $t >/dev/null || { echo "FAIL zmv-host-test: $t is missing"; exit 1; }; done
python3 -c 'import numpy' 2>/dev/null || { echo "FAIL zmv-host-test: Python's numpy is missing"; exit 1; }
cc -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/zmv-host-test" \
    tools/zmv-host-test.c user/zmv.c user/zcrc.c || { echo "FAIL zmv-host-test: the host build"; exit 1; }
"$T/zmv-host-test" hostile || exit 1
# the films: moving test pictures with a tone, a still picture (one keyframe, then SKIP), cuts every second, an odd
# size (padding blocks), noise (the RAW blocks' worst case), and a film without sound
F=$T/films; mkdir -p "$F"
ff() { ffmpeg -v error -nostdin -y "$@" || { echo "FAIL zmv-host-test: ffmpeg could not make a film"; exit 1; }; }
ff -f lavfi -i testsrc2=size=640x360:rate=25:duration=6 -f lavfi -i "sine=frequency=440:duration=6:sample_rate=44100" \
   -shortest -c:v ffv1 -c:a pcm_s16le "$F/moving.mkv"
ff -f lavfi -i "smptebars=size=320x240:rate=25:duration=3" -f lavfi -i "aevalsrc=0.4*sin(2*PI*(200+300*t)*t)|0.3*sin(2*PI*660*t):s=32000:d=3" \
   -shortest -c:v ffv1 -c:a pcm_s16le "$F/still.mkv"
ff -f lavfi -i "testsrc=size=200x150:rate=10:duration=4,hue=h=t*90" -f lavfi -i "anoisesrc=d=4:c=pink:a=0.3:r=22050" \
   -shortest -c:v ffv1 -c:a pcm_s16le "$F/odd.mkv"
ff -f lavfi -i "cellauto=s=160x96:rate=25:rule=110,format=rgb24" -t 2 -c:v ffv1 "$F/noise.mkv"
CASES=("moving|-p small" "moving|-p medium" "moving|-p large" "moving|-p medium -a pcm8 -q 9" "moving|-p small -q 1 -d 0"
       "still|-p medium --stereo" "odd|-p medium -s 198x150 -k 1" "noise|-p small -q 9" "moving|-p medium -a none")
fail=0
for c in "${CASES[@]}"; do
    IFS='|' read -r film opts <<<"$c"
    n=$(echo "$film $opts" | tr -c 'a-z0-9\n' '_')
    # shellcheck disable=SC2086
    if ! python3 -B tools/zmconv $opts --sums "$T/$n.want" "$F/$film.mkv" "$T/$n.zmv" 2>"$T/$n.err"; then
        echo "FAIL zmv-host-test: zmconv $opts $film: $(tail -1 "$T/$n.err")"; fail=1; continue
    fi
    if ! "$T/zmv-host-test" sums "$T/$n.zmv" >"$T/$n.got"; then
        grep -a FAIL "$T/$n.got"; fail=1; continue
    fi
    sz=$(stat -c %s "$T/$n.zmv"); fr=$(grep -vc audio "$T/$n.want")
    if cmp -s "$T/$n.want" "$T/$n.got"; then
        echo "PASS zmv-host-test: $film $opts: $fr frames and the sound as zmconv made them ($sz bytes)"
    else
        echo "FAIL zmv-host-test: $film $opts: the decoder differs from zmconv: $(diff "$T/$n.want" "$T/$n.got" | head -3 | tr '\n' ' ')"; fail=1
    fi
done
# damaged copies: none may fault (each run's sanitizers stop at the first)
for z in "$T"/moving__p_medium.zmv "$T"/still__p_medium___stereo.zmv "$T"/odd__p_medium__s_198x150__k_1.zmv; do
    [ -f "$z" ] || continue
    "$T/zmv-host-test" fuzz "$z" 7000 "$(stat -c %s "$z")" | tail -1 || { echo "FAIL zmv-host-test: fuzzing $(basename "$z") faulted"; fail=1; }
done
exit $fail
