#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The editor: type, move, unindent (Shift+Tab, ESC [ Z), save, quit, reopen, replace, undo/redo, all by serial key presses; the saved file is read back
# from the disk image and compared with what it must be.
cd "$(dirname "$0")/.." || exit 1
BD=${ZENIX_BUILD:-build}       # the build directory (make check gives every test a copy of its own)
make -s BUILD=$BD all >/dev/null 2>&1 || { echo "build failed"; exit 1; }
rm -f $BD/zenix.hdf; make -s BUILD=$BD $BD/zenix.hdf >/dev/null 2>&1
OUT=${ZENIX_OUT:-/tmp/zenix-edit}; mkdir -p $OUT
tools/run-test.sh fsuae/a1200-020-fast.fs-uae 300 tools/tests/edit-test.txt > $OUT/edit-regress.log 2>&1
debugfs -R "cat /tmp/e1.txt" $BD/zenix.hdf 2>/dev/null > $OUT/edit-regress.out
printf 'hellXo there\nsecond line\nthird\n' > $OUT/edit-regress.want
# replace all with a text the pattern matches again, from the end round to the start, saved through a symbolic link
debugfs -R "cat /tmp/e2.txt" $BD/zenix.hdf 2>/dev/null > $OUT/edit-regress2.out
printf 'xaax\nb\naax\n' > $OUT/edit-regress2.want
rc=0
# a hangup with text not saved: kept beside the file, the file itself not made
debugfs -R "cat /tmp/e3.txt.save" $BD/zenix.hdf 2>/dev/null > $OUT/edit-regress3.out
printf 'kept\ntext\n' > $OUT/edit-regress3.want
if cmp -s $OUT/edit-regress3.out $OUT/edit-regress3.want && ! debugfs -R "stat /tmp/e3.txt" $BD/zenix.hdf 2>/dev/null | grep -q Inode; then echo "PASS: a hangup keeps the text not saved in FILE.save"; else echo "FAIL: the text kept at a hangup:"; diff $OUT/edit-regress3.want $OUT/edit-regress3.out; rc=1; fi
if cmp -s $OUT/edit-regress2.out $OUT/edit-regress2.want; then echo "PASS: edit replaced all once round the text and saved through a link"; else echo "FAIL: the replaced file differs:"; diff $OUT/edit-regress2.want $OUT/edit-regress2.out; rc=1; fi
if cmp -s $OUT/edit-regress.out $OUT/edit-regress.want; then echo "PASS: edit typed, moved, saved, reopened, replaced and undone correctly"; else echo "FAIL: saved file differs:"; diff $OUT/edit-regress.want $OUT/edit-regress.out; exit 1; fi
exit $rc
