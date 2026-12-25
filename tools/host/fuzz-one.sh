#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# One libFuzzer run the way this project does them (one process, at idle priority, 2 GB of memory at most: the PC's
# rule since a fuzzed song took 29 GB), for the host tests' `fuzz [SECONDS]` parts:
#   tools/host/fuzz-one.sh NAME SECONDS WORKDIR SEEDS MAXLEN COMPILER-ARGUMENTS...
# builds WORKDIR/NAME from the arguments (clang, the fuzzer with ASan and UBSan), runs it for SECONDS on WORKDIR/corpus
# and the folder SEEDS (the tree's tools/host/fuzz-seeds/X, never written to), and prints one line: what was run, or
# what was found (the input then in WORKDIR/artifacts). Exit 0 nothing found, 1 found or no build, 77 no clang.
# Only one such run at a time on the whole PC: it waits for the lock file ZENIX_FUZZ_LOCK (default /tmp/zenix-fuzz.lock).
name=$1 secs=$2 d=$3 seeds=$4 maxlen=$5
shift 5
FCC=${FUZZCC:-clang}
command -v "$FCC" >/dev/null || { echo "SKIPPED fuzz $name: clang (libFuzzer) is missing"; exit 77; }
mkdir -p "$d/corpus" "$d/artifacts"
exec 8>>"${ZENIX_FUZZ_LOCK:-/tmp/zenix-fuzz.lock}"
flock 8
"$FCC" -std=gnu99 -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -o "$d/$name" "$@" 2>"$d/build.log" ||
    { tail -5 "$d/build.log"; echo "FAIL fuzz $name: does not build"; exit 1; }
echo "fuzz $name: $secs s, one process, 2 GB memory limit (log $d/fuzz.log)"
if ASAN_OPTIONS=${ASAN_OPTIONS:-hard_rss_limit_mb=2000} nice -n 19 "$d/$name" -max_total_time="$secs" -rss_limit_mb=2048 \
        -malloc_limit_mb=256 -max_len="$maxlen" -timeout=10 -artifact_prefix="$d/artifacts/" -print_final_stats=1 \
        "$d/corpus" "$seeds" >"$d/fuzz.log" 2>&1 8>&-; then
    echo "fuzz $name: $(grep -a 'stat::number_of_executed_units' "$d/fuzz.log" | awk '{ print $2 }') inputs run, $(ls "$d/corpus" | wc -l) in the corpus, $(grep -a 'cov:' "$d/fuzz.log" | tail -1 | sed 's/.*cov: \([0-9]*\).*/\1/') edges covered: nothing found"
else
    grep -a 'ERROR\|SUMMARY\|runtime error\|Test unit written' "$d/fuzz.log" | head -12
    echo "FAIL fuzz $name found something: $d/artifacts"
    exit 1
fi
