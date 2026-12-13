#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Put Zenith's display server on a test image as its package does (DESIGN D70 4.2): /sbin/displayd-zenith and the
# drop-in /etc/svctab.d/zenith, root's, written with the host's debugfs into the image's ext2 root.
# usage: tools/zenith-install.sh IMAGE.hdf BUILD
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
