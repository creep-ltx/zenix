#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# DESIGN D69 (docs/d69-checked-chips.md 13): the desktop's screenshot tests on a machine with an MMU, where the display
# server takes the kernel's checked grab (no register page: its blits through CON_BLIT, its Copper lists in the
# kernel's arenas through CON_COPPER): dpy-test, zdesk-test, drag-test (a window dragged by the Copper's playfield 2),
# screen-test (D55's screens with lists of their own) and intro-test (a screen's colours changed every frame), each
# with the same pixels it checks on the 68020, on the matrix A1200 with a 68040 (FS-UAE's MMU model) and, with
# DPY_MMU_CPUS="040 030", the 68030 too. Each run must also show the checked grab taken and nothing refused. Two checks
# that rest on the 68020's pace (the drag's pointer against the window, the module's place under zintro) are said
# there, not failed (DESIGN D69 15: emulator figures).
# usage: tools/dpy-mmu-test.sh [TEST ...]       (default: the five above)
cd "$(dirname "$0")/.." || exit 1
TESTS="${*:-dpy-test zdesk-test drag-test screen-test intro-test}"
OUT=${ZENIX_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/zenix-dpymmu.XXXXXX")}; mkdir -p "$OUT"
fail=0
for cpu in ${DPY_MMU_CPUS:-040}; do
    case $cpu in
    030) set='uae_mmu_model=68030' ;;
    040) set='uae_fpu_model=68040' ;;
    060) set='uae_fpu_model=68060' ;;
    *) echo "dpy-mmu-test: say 030, 040 or 060"; exit 2 ;;
    esac
    for t in $TESTS; do
        o="$OUT/$cpu-$t"; mkdir -p "$o"
        echo "dpy-mmu-test: $t on the $cpu with memory protection"
        DPY_CONF="fsuae/matrix/a1200-$cpu.fs-uae" ZENIX_FSUAE_SET="$set${ZENIX_FSUAE_SET:+;$ZENIX_FSUAE_SET}" \
            ZENIX_SERIAL="${ZENIX_SERIAL:-/tmp/zenix-dpymmu}-$cpu" ZENIX_OUT="$o" tools/$t.sh > "$o/out.txt" 2>&1
        rc=$?
        sed 's/^/  /' "$o/out.txt" | grep -E 'PASS|FAIL'
        s=$(cat "$o"/*serial*.txt "$o"/*.serial.log 2>/dev/null)
        if ! grep -q 'mmu: memory protection on' <<<"$s"; then echo "  FAIL $t ($cpu): protection was not on"; rc=1; fi
        if grep -q 'old display server\|the kernel refused\|Copper instruction refused' <<<"$s"; then
            echo "  FAIL $t ($cpu): the checked grab was not taken, or the kernel refused something:"
            grep 'old display server\|the kernel refused\|Copper instruction refused' <<<"$s" | head -3 | sed 's/^/    /'
            rc=1
        fi
        [ $rc = 0 ] && echo "PASS dpy-mmu-test $t ($cpu)" || { echo "FAIL dpy-mmu-test $t ($cpu) (see $o)"; fail=1; }
    done
done
exit $fail
