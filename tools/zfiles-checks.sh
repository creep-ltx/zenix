# SPDX-License-Identifier: GPL-2.0-only
# zenith-files' checks (sourced by tools/zfiles-test.sh after its runs: $L1 the 800 x 600 run's log, $L2 the 640 x 256
# run's, $L3 the chipset's, ls_of PATH lists a folder of the image, check NAME STATUS)
has() { grep -aq "$2" "$1"; }
has "$L1" 'zenith-files: window [0-9]* at 11,70 inside 380x300, view at 0,28, grid 4x3 cells of 88x64, status' &&
    has "$L1" 'zenith-files: window [0-9]* at 4\(08\|11\),70 inside 380x300, view at 0,28, grid 4x3 cells of 88x64, status'
check "two windows side by side, laid out as the script's clicks expect (no places at 380 pixels: a 4 x 3 grid; b at 411 as asked, or 408 placed before the session was up)" $?
has "$L1" 'zenith-files: folder /root/zf/a, 6 entries' && has "$L1" 'zenith-files: thumbnail sunset.png'
check "folder a read (Tool.info paired with Tool), the PNG's thumbnail made by the helper" $?
A=$(ls_of /root/zf/a) Bl=$(ls_of /root/zf/b) D=$(ls_of /root/zf/a/Docs)
has "$L1" 'zenith-files: drag 1 items: [1-9]' && has "$L1" 'zenith-files: drop of 1 items into /root/zf/b (copy;' &&
    echo "$A" | grep -q ' notes.txt$'
check "a file dragged from window a onto b is copied there (DPY_DND, EV_DROP, DND_GET; the original kept)" $?
has "$L1" 'zenith-files: op 1 done 1 of 1' && ! echo "$A" | grep -q ' song.mod$'
check "Ctrl-X in a, Ctrl-V in b: moved (mv -v, gone from a)" $?
has "$L1" 'zenith-files: drop of 1 items into /root/zf/a/Docs (copy;' && echo "$D" | grep -q ' sunset.png$'
check "dropped on the Docs folder's icon: copied into Docs" $?
has "$L1" 'zenith-files: filter "no": 1 match'
check "letters typed filter the folder as they come (search as you type)" $?
has "$L1" 'zenith-files: renamed to renamed.txt' && echo "$Bl" | grep -q ' renamed.txt$' && ! echo "$Bl" | grep -q ' notes.txt$'
check "F2: renamed through the kit's dialog" $?
has "$L1" 'zenith-files: new folder New folder' && echo "$Bl" | grep -q ' New folder$'
check "Ctrl-K: a new folder" $?
T=$(ls_of /.local/share/Trash/files) I=$(debugfs -R "cat /.local/share/Trash/info/song.mod.trashinfo" "$B/zenix.hdf" 2>/dev/null)
echo "$T" | grep -q ' song.mod$' && ! echo "$Bl" | grep -q ' song.mod$' && echo "$I" | grep -q '^Path=/root/zf/b/song.mod$' &&
    echo "$I" | grep -q '^DeletionDate=[0-9]\{4\}-[0-9][0-9]-[0-9][0-9]T[0-9][0-9]:[0-9][0-9]:[0-9][0-9]$'
check "Del: moved to the trash (~/.local/share/Trash/files, its .trashinfo saying where it was)" $?
has "$L1" 'zenith-files: op 0 done 2 of 2' && echo "$Bl" | grep -q ' Tool$' && echo "$Bl" | grep -q ' Tool.info$'
check "Ctrl-C in a, Ctrl-V in b: Tool copied with its Amiga icon (cp -rv, the progress counted: 2 of 2)" $?
[ "$(debugfs -R "cat /root/zf/dropped" "$B/zenix.hdf" 2>/dev/null)" = "'/root/zf/a/notes.txt'" ]
check "a file dropped on a terminal: its path typed there, quoted for the shell (EV_DROP to another program)" $?
has "$L1" 'zenith: dropped 1 on the desktop: opened ([1-9]'
check "a file dropped on the desktop: the session opens it (zenith-files -o)" $?
BIGN=${BIG:-3000}
has "$L1" "zenith-files: folder /root/zf/big read, $BIGN entries, in" &&
    has "$L1" "zenith-files: cursor $((BIGN - 1)) file$(printf %05d $((BIGN - 1))).txt" &&
    has "$L1" 'zenith-files: filter "2999": 1 match'
check "a folder of $BIGN entries read in steps; Shift-Right to its last entry, its filter" $?
[ "$(grep -ac 'ztgallery: await themed' "$L1")" = 3 ] && [ "$(ls "$OUT"/d[1-5].png 2>/dev/null | wc -l)" = 5 ]
check "screenshots in Daylight (icons; the list), Heritage and Undercity after live switches, and the big folder" $?
has "$L2" 'zenith-files: window [0-9]* at [0-9]*,[0-9]* inside 630x186, view at 108,22, list 1x7 cells' &&
    [ -s "$OUT/e1.png" ] && [ -s "$OUT/e2.png" ]
check "640 x 256: the window fits below the panel; the places, then the list (a low window: 7 rows, D108), and the icons (screenshots)" $?
grep -a 'zenith-files: window' "$L1" "$L2" | sed -n 's/.*inside \([0-9]*\)x\([0-9]*\), view at \([0-9]*\),\([0-9]*\), [a-z]* \([0-9]*\)x\([0-9]*\) cells of \([0-9]*\)x\([0-9]*\), status \([0-9]*\),.*/\1 \2 \3 \4 \5 \6 \7 \8 \9/p' |
    awk '{ n++; if ($3 + $5 * $7 > $1 || $4 + $6 * $8 > $2 - $9 || $5 < 1 || $6 < 1) bad = 1 } END { exit bad || n < 4 }'
check "every layout said fits its window (cells inside the view above the status line, at least one row and column)" $?
has "$L3" 'zenith-files: window [0-9]* at' && [ -s "$OUT/zf-chip.png" ] && [ -s "$OUT/zf-chiplist.png" ]
check "on the chipset (640 x 256, 16 pens, zdesk, tall pixels): the same program in the pens' look (FS-UAE's screenshots)" $?
