#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The tests' fixed sleeps may not grow (audit 2026-12-24 SYS-07: about 2,100 "sleep N" lines in the test scripts,
# each a guess at how long the Amiga or the PC needs; they pass by margin, and the margin shrinks on a busy PC).
# A test waits for what it needs (`wait TEXT` on the serial port, a mark the program prints), not for a time.
#   tools/sleep-check.sh            every script's count against tools/tests/sleep-baseline.txt: a script with more
#                                   sleeps than its line there, or a new script with more than 5, fails (docs-check
#                                   runs this)
#   tools/sleep-check.sh --worst    the 25 scripts with the most sleeps
#   tools/sleep-check.sh --update   rewrite the baseline from the tree (after sleeps were removed; a raise is a
#                                   change to that file a reviewer sees, and needs its reason in the commit)
# Counted: lines that are just "sleep N" (the serial scripts in tools/tests and in the test scripts' here-documents,
# and the PC's own sleeps in the scripts).
cd "$(dirname "$0")/.." || exit 1
BASE=tools/tests/sleep-baseline.txt
count() {
    grep -cE '^[[:space:]]*sleep [0-9.]+[[:space:]]*(#.*)?$' tools/*.sh tools/host/*.sh tools/tests/*.txt tools/tests/*/*.txt 2>/dev/null |
        awk -F: '$2 > 0 { print $2, $1 }' | LC_ALL=C sort -k2
}
case "$1" in
--worst) count | sort -rn | head -25; exit 0 ;;
--update) { echo "# sleeps per test script (tools/sleep-check.sh): COUNT FILE; a count may only go down"; count; } >"$BASE"
          echo "sleep-check: $BASE rewritten: $(count | awk '{ s += $1 } END { print s }') sleeps in $(count | wc -l) files"; exit 0 ;;
esac
bad=0
while read -r n f; do
    was=$(awk -v f="$f" '$2 == f { print $1 }' "$BASE")
    if [ -z "$was" ]; then
        [ "$n" -le 5 ] || { echo "sleep-check: $f is new and has $n fixed sleeps (at most 5: wait for the output instead)"; bad=1; }
    elif [ "$n" -gt "$was" ]; then
        echo "sleep-check: $f has $n fixed sleeps, $((n - was)) more than before ($BASE): wait for the output instead"; bad=1
    fi
done < <(count)
exit $bad
