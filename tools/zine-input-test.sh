#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# ZINE's input for programs (docs/d29-zine.md 16.17) in FS-UAE: the test program zinput (tools/tests/zine/zinput.S)
# runs under ZINE while keys are pressed on the emulated keyboard (wtype in the headless cage rig, tools/shot.py's
# `shot key-NAME`): a, b, c, F1, the fire button of a joystick in port 0 (the left mouse button's line: FS-UAE's
# keyboard joystick, Right Ctrl) and q (zinput ends at q's key-up). The window is on a screen of its own (IntuitionBase's FirstScreen checked). zinput writes what reached it each way (a window's IDCMP through gadtools,
# console.device's reads, an input.device handler, keyboard.device, keymap.library, lowlevel.library's interrupts,
# GetKey and ReadJoyPort); the line is compared.
# The machine: the A1200 with 4 MB fast RAM (68EC020); MACH=060 the 68060 one. ZENIX_SERIAL=/tmp/name gives the run
# its own serial port, ZENIX_OUT its folder.
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
OUT=${ZENIX_OUT:-/tmp/zenix-zinput}; mkdir -p $OUT
CONF=fsuae/a1200-020-fast.fs-uae
[ "$MACH" = 060 ] && CONF=fsuae/zine/a1200-060fpu.fs-uae
sed 's/^joystick_port_0 = .*/joystick_port_0 = keyboard/' $CONF > $OUT/zinput.fs-uae
grep -q '^joystick_port_0' $OUT/zinput.fs-uae || echo 'joystick_port_0 = keyboard' >> $OUT/zinput.fs-uae
sed -i "s|\(\.\./\)*build/|$(realpath $BD)/|g" $OUT/zinput.fs-uae    # ../build/, and ../../build/ in fsuae/zine/'s 68060
cat > $OUT/script.txt <<'EOF'
wait zenix:/# 240
sleep 2
shot key-Shift_L
sleep 1
send zine /tests/zine/zinput; echo zinput-rc=$?\r
wait ZINE: handing the machine 60
sleep 8
shot key-a
sleep 0.5
shot key-b
sleep 0.5
shot key-c
sleep 0.5
shot key-F1
sleep 0.5
shot key-Control_R:400
sleep 1
shot key-q
wait zinput-rc= 60
sleep 1
send zine /tests/zine/zstop b; echo zstop-b-rc=$?\r
wait zstop-b-rc= 90
send zine /tests/zine/zstop k; echo zstop-k-rc=$?\r
wait ZINE: handing the machine to zstop 60
wait zine: filesystems synced 60
shot key-Escape
shot key-ctrl+Escape
wait zstop-k-rc= 90
send zine /tests/zine/zstop n; echo zstop-n-rc=$?\r
wait ZINE: handing the machine to zstop 60
wait zine: filesystems synced 60
shot key-Escape
shot key-ctrl+Escape
wait zstop-n-rc= 90
send zine -t /tests/zine/gcalls ask me; echo askme-rc=$?\r
wait ZINE: handing the machine to gcalls 60
wait zine: filesystems synced 60
wait gcalls: a question is up 60
shot ask
shot key-logo+v
wait gcalls: the alert is up 30
shot key-Control_R:400
wait gcalls: the last question is up 30
shot key-Escape
shot key-ctrl+Escape
wait askme-rc= 90
send zine /tests/zine/gcalls ras; echo ras-rc=$?\r
wait ZINE: handing the machine to gcalls 60
wait zine: filesystems synced 60
shot ras0
shot ras
wait ras-rc= 90
EOF
ZENIX_SERIAL=${ZENIX_SERIAL:-/tmp/zenix-zinput-serial} SHOT_LIMIT=400 python3 tools/shot.py $OUT/zinput.fs-uae $OUT/script.txt $OUT/run > $OUT/shot.out 2>&1
log=$(tr -d '\r' < $OUT/run.serial.log 2>/dev/null)
line=$(echo "$log" | grep -a '^zinput: console' | tail -1)
pass=1
chk() { if echo "$line" | grep -Eq "$1"; then echo "PASS $2"; else echo "FAIL $2: $line"; pass=0; fi; }
echo "$log" | grep -aq '^zinput-rc=0' && echo "PASS zinput ended by the q key (return code 0)" || { echo "FAIL zinput: $(echo "$log" | grep -a 'zinput\|ZINE' | tail -4)"; pass=0; }
chk 'console abc\^0~' "console.device's CMD_READ: a b c and F1 as CSI 0 ~"
chk 'vanilla abcq ' "IDCMP VANILLAKEY through GT_GetIMsg: a b c q (F1 has no character)"
chk ' raw 50 ' "IDCMP RAWKEY: F1's code 0x50"
chk ' keyboard 20 ' "keyboard.device's KBD_READEVENT: the first key, a (0x20)"
chk ' handler ([1-9][0-9]) ' "the input.device handler saw the key events (10 or more: five keys down and up)"
chk ' buttons DU ' "IDCMP MOUSEBUTTONS: SELECTDOWN and SELECTUP from port 0's button"
chk ' map A ' "keymap.library's MapRawKey: Shift+a is A"
chk ' gadtools 1 ' "gadtools: CreateContext, CreateGadgetA, FreeGadgets, CreateMenusA (user data), FreeMenus"
chk ' front 1 ' "IntuitionBase's FirstScreen: the screen shown (the window is on it)"
chk ' rows 312 ' "GetDisplayInfoData: the PAL monitor's 312 rows (DTAG_MNTR)"
chk ' lowlevel 0 23 ' "lowlevel.library: SystemControlA took its tags (0); ReadJoyPort: port 0 a mouse, port 1 a joystick"
chk ' lowlevel 0 23 20 ' "lowlevel.library's GetKey in its keyboard interrupt: the first key, a (0x20)"
chk ' lowlevel 0 23 20 ([5-9]|[1-9][0-9]+) [1-9][0-9][0-9]+ [1-9][0-9][0-9]+ ([2-9]|[1-9][0-9]+)$' "lowlevel.library: AddKBInt (5 or more key events), AddVBlankInt and a 20 ms AddTimerInt (100 or more each), ElapsedTime (2 s or more)"
echo "$log" | grep -aq '^ZINE: zinput ended (return code 0) after .*Zenix is back' && echo "PASS Zenix is back" || { echo "FAIL Zenix is not back"; pass=0; }
# 16.38: the program stopped by hand. zstop holds both buttons 2 s, lets go for 0.2 s, then holds them: 100 + 10 + 150
# frames and the 10 before, then the 5 s the stop waits for the buttons to be let go (they never are): 10 s; a count
# that did not start over would end it after 8
b=$(echo "$log" | grep -a '^ZINE: zstop was stopped by hand after')
n=$(echo "$b" | head -1 | sed 's/.* after \([0-9]*\) s.*/\1/')
echo "$log" | grep -aq '^zstop-b-rc=0' && [ "${n:-0}" -ge 10 ] && echo "PASS both mouse buttons held for 3 s stop a program with its own vector at \$6C ($n s)" || { echo "FAIL buttons: $b"; pass=0; }
echo "$log" | grep -aq '^zstop-k-rc=0' && echo "$log" | grep -aq '^zstop-n-rc=0' && [ "$(echo "$b" | wc -l)" = 3 ] && echo "PASS Ctrl+Esc stops it, with and without the keyboard's interrupt; the VBR reads 0 (movec to d0 and a0)" || { echo "FAIL Ctrl+Esc: $(echo "$log" | grep -a 'zstop' | tail -3)"; pass=0; }
# 16.73: a question answered by Left Amiga+V, an alert by the left mouse button, and Ctrl+Esc while a question is up
echo "$log" | grep -aq '^gcalls: answered 1 1$' && echo "PASS a question answered with Left Amiga+V, an alert with the left mouse button (TRUE)" || { echo "FAIL the question and the alert: $(echo "$log" | grep -a '^gcalls: a\|^ZINE: gcalls' | tail -3)"; pass=0; }
echo "$log" | grep -aq '^ZINE: gcalls was stopped by hand after' && echo "$log" | grep -aq '^askme-rc=0' && echo "PASS Ctrl+Esc stops a program while its question is up" || { echo "FAIL Ctrl+Esc with a question: $(echo "$log" | grep -a '^gcalls: a\|^ZINE: gcalls' | tail -3)"; pass=0; }
# 16.40: a View's RasInfo is read at MakeVPort and not again: gcalls wipes it after that, its green plane is shown
g=$(python3 -c 'import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
r, g, b = im.getpixel((im.width * 2 // 5, im.height * 2 // 5))
print("green" if g > 200 and r < 60 and b < 60 else (r, g, b))' $OUT/run-ras.png 2>&1 | tail -n 1)
case $g in green) echo "PASS a View whose RasInfo is gone after MakeVPort is shown" ;;
*) echo "FAIL a View whose RasInfo is gone after MakeVPort: the middle is $g"; pass=0 ;; esac
[ $pass = 1 ] && echo "zine-input-test: all passed" || { echo "zine-input-test: FAILED (log $OUT/run.serial.log)"; exit 1; }
