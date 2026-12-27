#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Put Zenith's display server on a test image as its package does (DESIGN D70 4.2): /sbin/displayd-zenith and the
# drop-in /etc/svctab.d/zenith, root's, written with the host's debugfs into the image's ext2 root.
# usage: tools/zenith-install.sh IMAGE.hdf BUILD   (ZENITH_THEMES="daylight ...": these themes, not the package
#        zenith's six: a test that counts its way down the Theme menu, or wants one of the package zenith-themes)
cd "$(dirname "$0")/.." || exit 1
img=$1 b=$2
[ -f "$b/displayd-zenith.zx" ] || { echo "zenith-install: $b/displayd-zenith.zx is missing" >&2; exit 1; }
debugfs -w -f - "$img" >/dev/null 2>&1 <<EOD
mkdir /etc/svctab.d
sif /etc/svctab.d mode 040755
sif /etc/svctab.d uid 0
sif /etc/svctab.d gid 0
rm /sbin/displayd-zenith
write $b/displayd-zenith.zx /sbin/displayd-zenith
sif /sbin/displayd-zenith mode 0100755
sif /sbin/displayd-zenith uid 0
sif /sbin/displayd-zenith gid 0
rm /etc/svctab.d/zenith
write display/server/zenith.svctab /etc/svctab.d/zenith
sif /etc/svctab.d/zenith mode 0100644
sif /etc/svctab.d/zenith uid 0
sif /etc/svctab.d/zenith gid 0
EOD
debugfs -R 'stat /etc/svctab.d/zenith' "$img" 2>/dev/null | grep -q '^Inode:' || { echo "zenith-install: not written" >&2; exit 1; }
# D122: the themes need about 10 MB of the image's 1 KB blocks (their 2x pictures and icons); an image
# file with less room free is grown by 24 MB first (debugfs fails quietly on a full disk: the library, the fonts and
# the rest of the package would be missing)
free=$(dumpe2fs -h "$img" 2>/dev/null | awk -F: '/^Free blocks/ {gsub(/ /, "", $2); print $2}')
bsz=$(dumpe2fs -h "$img" 2>/dev/null | awk -F: '/^Block size/ {gsub(/ /, "", $2); print $2}')
if [ -f "$img" ] && [ -n "$free" ] && [ -n "$bsz" ] && [ $((free * bsz)) -lt $((12 << 20)) ]; then
    size=$(( ($(stat -c %s "$img") >> 20) + 24 ))
    e2fsck -fy "$img" >/dev/null 2>&1
    resize2fs "$img" "${size}M" >/dev/null 2>&1 || { echo "zenith-install: $img could not be grown to ${size} MB" >&2; exit 1; }
fi
# D70 stages 4-5: Zenith's themes (/usr/share/themes/NAME/, display/zt/themes) and Go Medium, as the package
# zenith gives them
{
    echo "mkdir /usr/share/themes"
    for d in display/zt/themes/*/; do
        t=$(basename "$d")
        case " ${ZENITH_THEMES:-daylight heritage undercity wb13 wb3 wb4} " in *" $t "*) ;; *) continue;; esac
        find "$d" -type d | sort | while read -r f; do      # (the theme, 2x, icons/16, icons/32, icons/64)
            f=${f%/}; echo "mkdir /usr/share/themes/${f#display/zt/themes/}"
        done
        find "$d" -type f | sort | while read -r f; do
            rel=${f#display/zt/themes/}
            echo "rm /usr/share/themes/$rel"
            echo "write $f /usr/share/themes/$rel"
        done
    done
    # D70 stage 6: the session, its line for dlogin's list, the launcher's programs (when built)
    if [ -f "$b/libzt.1" ]; then         # D72: the kit's shared library (every Zenith program binds to it at load)
        echo "rm /lib/libzt.1"; echo "write $b/libzt.1 /lib/libzt.1"; echo "sif /lib/libzt.1 mode 0100755"
    fi
    if [ -f "$b/zenith.zx" ]; then
        echo "rm /bin/zenith"; echo "write $b/zenith.zx /bin/zenith"; echo "sif /bin/zenith mode 0100755"
        if [ -f "$b/zenith-files.zx" ]; then      # D70 stage 9: the file manager
            echo "rm /bin/zenith-files"; echo "write $b/zenith-files.zx /bin/zenith-files"
            echo "sif /bin/zenith-files mode 0100755"
        fi
        if [ -f "$b/zenith-view.zx" ]; then       # D70 stage 10: the viewer and the picture decoders
            echo "rm /bin/zenith-view"; echo "write $b/zenith-view.zx /bin/zenith-view"
            echo "sif /bin/zenith-view mode 0100755"
            echo "mkdir /lib/img"; echo "sif /lib/img mode 040755"
            for f in jpeg png bmp ilbm gif; do
                echo "rm /lib/img/$f"; echo "write $b/img-$f.zx /lib/img/$f"; echo "sif /lib/img/$f mode 0100755"
            done
        fi
        if [ -f "$b/zenith-term.zx" ]; then       # D70 stage 11: the terminal
            echo "rm /bin/zenith-term"; echo "write $b/zenith-term.zx /bin/zenith-term"
            echo "sif /bin/zenith-term mode 0100755"
        fi
        if [ -f "$b/zenith-edit.zx" ]; then       # D70 stage 13: the editor and its syntax files
            echo "rm /bin/zenith-edit"; echo "write $b/zenith-edit.zx /bin/zenith-edit"
            echo "sif /bin/zenith-edit mode 0100755"
            echo "mkdir /usr/share/zenith-edit"; echo "mkdir /usr/share/zenith-edit/syntax"
            for f in display/edit/syntax/*; do
                echo "rm /usr/share/zenith-edit/syntax/${f##*/}"
                echo "write $f /usr/share/zenith-edit/syntax/${f##*/}"
            done
        fi
        if [ -f "$b/zenith-settings.zx" ]; then   # D70 stage 12: the settings
            echo "rm /bin/zenith-settings"; echo "write $b/zenith-settings.zx /bin/zenith-settings"
            echo "sif /bin/zenith-settings mode 0100755"
        fi
        for t in calc monitor shot software mdview help archive connect pdf amiga look; do   # D71, D88: the small tools (when built)
            if [ -f "$b/zenith-$t.zx" ]; then
                echo "rm /bin/zenith-$t"; echo "write $b/zenith-$t.zx /bin/zenith-$t"; echo "sif /bin/zenith-$t mode 0100755"
            fi
        done
        if [ -f "$b/calday.zx" ]; then          # D73: the calendar pop-up's .ics reader
            echo "mkdir /lib/zenith"; echo "sif /lib/zenith mode 040755"
            echo "rm /lib/zenith/calday"; echo "write $b/calday.zx /lib/zenith/calday"; echo "sif /lib/zenith/calday mode 0100755"
        fi
        echo "mkdir /etc/dlogin.d"; echo "sif /etc/dlogin.d mode 040755"
        echo "sif /etc/dlogin.d uid 0"; echo "sif /etc/dlogin.d gid 0"
        echo "rm /etc/dlogin.d/zenith"; echo "write display/zenith/zenith.dlogin /etc/dlogin.d/zenith"
        echo "sif /etc/dlogin.d/zenith mode 0100644"
        echo "sif /etc/dlogin.d/zenith uid 0"; echo "sif /etc/dlogin.d/zenith gid 0"
        echo "mkdir /usr/share/zenith"; echo "mkdir /usr/share/zenith/apps"
        for f in display/zenith/apps/*.app; do
            echo "rm /usr/share/zenith/apps/$(basename "$f")"; echo "write $f /usr/share/zenith/apps/$(basename "$f")"
        done
    fi
    echo "rm /usr/share/fonts/truetype/go-medium.ttf"
    echo "write display/ttf/go-medium.ttf /usr/share/fonts/truetype/go-medium.ttf"
    echo "rm /usr/share/fonts/truetype/go-mono.ttf"
    echo "write display/ttf/go-mono.ttf /usr/share/fonts/truetype/go-mono.ttf"
    # D122: Classic, the Workbench themes' 8 x 8 face (tools/mkclassicfont.py)
    echo "mkdir /usr/share/fonts/amiga/classic"
    echo "rm /usr/share/fonts/amiga/classic.font"
    echo "write display/zt/fonts/classic.font /usr/share/fonts/amiga/classic.font"
    echo "rm /usr/share/fonts/amiga/classic/8"
    echo "write display/zt/fonts/classic/8 /usr/share/fonts/amiga/classic/8"
} | debugfs -w -f - "$img" >/dev/null 2>&1
debugfs -R 'stat /usr/share/themes/undercity/theme' "$img" 2>/dev/null | grep -q '^Inode:' ||
    { echo "zenith-install: the themes were not written" >&2; exit 1; }
for f in /usr/share/fonts/amiga/classic/8 /usr/share/fonts/truetype/go-mono.ttf $([ -f "$b/libzt.1" ] && echo /lib/libzt.1); do
    debugfs -R "stat $f" "$img" 2>/dev/null | grep -q '^Inode:' || { echo "zenith-install: $f was not written" >&2; exit 1; }
done
