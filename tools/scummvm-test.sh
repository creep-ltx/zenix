#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ScummVM for Zenix (DESIGN D140, docs/d140-scummvm.md), the optional package scummvm, in FS-UAE through the cage rig:
#  menu: an A1200 with a 68060: --version, --help, an unknown option, a folder without the game and their exit statuses; without a
#        game ScummVM's own window on an AGA screen; Ctrl+Q; the settings file made
#  game: a 68040 at the PC's speed: Beneath a Steel Sky's opening, Esc to its first room, F5's panel, Ctrl+Q:
#        the pictures compared with tools/tests/scummvm.grid; sound mixed without a gap longer than the lead
#  card: a 68040 at the PC's speed with a Picasso II+: -f beside the card's desktop (the Amiga's picture), Alt+Return: a window on the card, and back
#        (the window clicked first: without a desktop's manager a new window has no keys; all of it within half a minute, or the game's hero is found and shot)
#  lost: as game, without a sound server: played all the same, in silence; the display server killed under it: it ends by itself
# game, card and lost want the game's floppy or CD files: $ZENIX_SKY, a folder with sky.dnr and sky.dsk (scummvm.org gives them
# away; they are not ours to ship): without it, or without the package in the build, a part says SKIP.
# usage: tools/scummvm-test.sh [menu] [game] [card] [lost]     (ZENIX_SERIAL, ZENIX_OUT, ZENIX_BUILD as the other tests)
cd "$(dirname "$0")/.." || exit 1
export ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-scummvm-serial}
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-scummvm.XXXXXX")}; mkdir -p "$OUT"
SRC=${ZENIX_BUILD:-build}
pass=1
check() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; pass=0; fi; }
[ "$(cat "$SRC/scummvm.rc" 2>/dev/null)" = 0 ] || { echo "SKIP scummvm: the package is not in this build ($(tail -1 "$SRC/scummvm.why" 2>/dev/null))"; exit 0; }

run() {         # run NAME CONF [fsuae settings]: $OUT/NAME-script.txt on a copy of the build with the package in it
    local n=$1 B=$OUT/$1-build f
    mkdir -p "$B"; cp --reflink=auto "$SRC/zenix.adf" "$SRC/zenix.hdf" "$B/"
    e2fsck -fy "$B/zenix.hdf" >/dev/null 2>&1; resize2fs "$B/zenix.hdf" 120M >/dev/null 2>&1
    { echo "write $SRC/scummvm/scummvm.zx /bin/scummvm"; echo "sif /bin/scummvm mode 0100755"; echo "mkdir /usr/share/scummvm"
      echo "write $SRC/scummvm/sky.cpt /usr/share/scummvm/sky.cpt"; echo "mkdir /sky"
      [ -z "$ZENIX_SKY" ] || for f in sky.dnr sky.dsk; do echo "write $ZENIX_SKY/$f /sky/$f"; done; } > "$OUT/$n.cmd"
    # (the card's part: Zenith's display server, for deep colours, in the plain one's place)
    [ "$n" != card ] || { tools/zenith-install.sh "$B/zenix.hdf" "$SRC" >/dev/null || exit 1
        printf '%s\n' "rm /sbin/displayd" "write $SRC/displayd-zenith.zx /sbin/displayd" "sif /sbin/displayd mode 0100755"; } >> "$OUT/$n.cmd"
    debugfs -w -f "$OUT/$n.cmd" "$B/zenix.hdf" > "$OUT/$n-debugfs.log" 2>&1
    ZENIX_FSUAE_SET="zorro_iii_memory=32768${3:+;$3}" ZENIX_BUILD=$B python3 tools/fsuae_conf.py "$2" "$OUT/$n.fs-uae" || exit 1
    ZOOMOUT=0 SHOT_LIMIT=500 timeout -k 20 800 python3 tools/shot.py "$OUT/$n.fs-uae" "$OUT/$n-script.txt" "$OUT/$n" > "$OUT/$n-shot.log" 2>&1
    tr -d '\r' < "$OUT/$n.serial.log" | sed 's/\x1b\[[0-9;]*[mKD]//g' > "$OUT/$n-serial.txt"
    L=$OUT/$n-serial.txt
}
FAST="uae_cpu_speed=max;uae_cpu_cycle_exact=false;uae_cycle_exact=false;accuracy=0"        # (the CPU as fast as the PC makes it: a game to play)
grid() { python3 tools/scummvm-grid.py "$1" "$OUT/$2.png" "$OUT/$2.txt"; }    # grid NAME PICTURE: as tools/tests/scummvm.grid has it

menu_run() {
    cat > "$OUT/menu-script.txt" <<'EOS'
wait zenix:/# 150
send scummvm --version; echo v-rc=$?; scummvm --version | cat; echo p-rc=$?\r
wait p-rc=[0-9] 60
send scummvm --help | grep -c -- --path; scummvm --bogus; echo b-rc=$?\r
wait b-rc=[0-9] 60
send scummvm -p /etc sky; echo n-rc=$?\r
wait n-rc=[0-9] 90
send (sleep 40; gcontest keys 63 10 90 e3) & scummvm; echo m-rc=$?\r
sleep 28
shot menu
wait m-rc=[0-9] 40
send ls ~/.config/scummvm; echo end-$((40+2))\r
wait end-42 30
EOS
    run menu fsuae/matrix/a1200-060.fs-uae
    [ "$(grep -a -c 'ScummVM 2\.5\.1 (Jan 23 2022' "$L")" = 2 ] && grep -a -q '^v-rc=0' "$L"; check "menu: --version: 2.5.1, status 0, through a pipe too" $?
    grep -a -q "Unrecognized option '--bogus'" "$L" && grep -a -q '^b-rc=1' "$L"; check "menu: an unknown option is refused, status 1" $?
    grep -a -q '^n-rc=[1-9]' "$L"; check "menu: a folder without the game: a status that is not 0" $?
    grid menu menu-menu; check "menu: ScummVM's own window on a screen of its own" $?
    grep -a -q '^m-rc=0' "$L"; check "menu: Ctrl+Q ends it, status 0" $?
    grep -a -q '^scummvm.ini' "$L"; check "menu: its settings in ~/.config/scummvm" $?
}
game_run() {
    [ -f "$ZENIX_SKY/sky.dnr" ] || { echo "SKIP game: no game files (ZENIX_SKY)"; return; }
    cat > "$OUT/game-script.txt" <<'EOS'
wait zenix:/# 150
send export ZENIX_SCUMMVM_STATS=1; (sleep 90; gcontest keys 45 c5; sleep 20; echo k1-$((40+2)); sleep 8; gcontest keys 54 d4; sleep 10; echo k2-$((40+2)); sleep 8; gcontest keys 63 10 90 e3) & scummvm -p /sky sky; echo g-rc=$?\r
wait BASS version 90
sleep 6
shot opening
wait k1-42 150
shot room
wait k2-42 40
shot panel
wait g-rc=[0-9] 40
send echo end-$((40+2))\r
wait end-42 30
EOS
    run game fsuae/matrix/a1200-040.fs-uae "$FAST"
    grid opening game-opening; check "game: the opening's picture" $?
    grid room game-room; check "game: Esc: the first room" $?
    grid panel game-panel; check "game: F5: the game's panel" $?
    grep -a -q '^g-rc=0' "$L"; check "game: Ctrl+Q ends it, status 0" $?
    grep -a '^sound: ' "$L" | tr -d ',' | awk '{ exit !($2 > 20000) }'; check "game: sound was played ($(grep -a '^sound: ' "$L"))" $?
}
card_run() {
    [ -f "$ZENIX_SKY/sky.dnr" ] || { echo "SKIP card: no game files (ZENIX_SKY)"; return; }
    cat > "$OUT/card-script.txt" <<'EOS'
wait zenix:/# 180
send : > /tmp/c1; dpytest -f /tmp/c1 > /tmp/d.log 2>&1 &\r
sleep 12
send (sleep 60; gcontest keys 45 c5; sleep 20; echo k1-$((40+2)); sleep 5; gcontest keys 64 44 c4 e4; sleep 4; echo k2-$((40+2)); sleep 5; gcontest mouse 0,0,1 0,0,0; gcontest keys 64 44 c4 e4; sleep 4; echo k3-$((40+2)); sleep 5; gcontest keys 63 10 90 e3) & scummvm -f -p /sky sky; echo c-rc=$?\r
wait k1-42 120
shot screen
wait k2-42 40
shot window
wait k3-42 40
shot again
wait c-rc=[0-9] 60
send (sleep 25; echo k4-$((40+2)); sleep 5; pkill -x scummvm) & scummvm; echo d-rc=$?\r
wait k4-42 60
shot auto
wait d-rc=[0-9] 60
send (sleep 25; echo k5-$((40+2)); sleep 5; pkill -x scummvm) & scummvm -F; echo f-rc=$?\r
wait k5-42 60
shot forced
wait f-rc=[0-9] 60
EOS
    run card fsuae/a1200-020-fast.fs-uae "cpu=68040-NOMMU;fast_memory=4096;$FAST;graphics_card=picasso-ii+;graphics_card_memory=2048;window_width=800;window_height=600;zoom=auto"
    grep -a -q 'a window instead' "$L"; [ $? = 1 ]; check "card: -f gives a screen of its own beside the card's desktop" $?
    grid room card-screen; check "card: the game on the Amiga's own picture" $?
    grid window card-window; check "card: Alt+Return: in a window on the card" $?
    grid room card-again; check "card: Alt+Return: the screen again" $?
    grep -a -q '^c-rc=0' "$L"; check "card: Ctrl+Q ends it, status 0" $?
    grid launcher card-auto; check "card: without an option: in a window on the card's desktop" $?
    grid launcher2 card-forced; check "card: -F: in a window too" $?
    [ "$(grep -a -c '^[df]-rc=0' "$L")" = 2 ]; check "card: a signal ends it, status 0" $?
}
lost_run() {
    [ -f "$ZENIX_SKY/sky.dnr" ] || { echo "SKIP lost: no game files (ZENIX_SKY)"; return; }
    cat > "$OUT/lost-script.txt" <<'EOS'
wait zenix:/# 150
send mv /sbin/sndd /sbin/sndd.off; (sleep 60; gcontest keys 45 c5; sleep 20; echo k1-$((40+2)); sleep 5; kill -9 $(pgrep displayd)) & scummvm -p /sky sky; echo l-rc=$?\r
wait k1-42 150
shot room
wait l-rc=[0-9] 40
EOS
    run lost fsuae/matrix/a1200-040.fs-uae "$FAST"
    grep -a -q "no sound for now" "$L"; check "lost: no sound server: said" $?
    grid room lost-room; check "lost: the game is played without it" $?
    grep -a -q '^l-rc=0' "$L"; check "lost: the display server killed: the game ends by itself" $?
}
for s in ${*:-menu game card lost}; do
    case "$s" in
    menu|game|card|lost) "${s}_run" ;;
    *) echo "scummvm-test: no part '$s'"; exit 2 ;;
    esac
done
[ $pass = 1 ] && echo "scummvm-test: PASS" || { echo "scummvm-test: FAIL (see $OUT)"; exit 1; }
