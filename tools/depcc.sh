#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The build's compiler (the Makefile's CC): ${TOOLPREFIX}gcc, and for every compile (-c or -S with -o OUT) also
# "-MMD -MP -MF OUT.dep", so the compiler itself writes down which headers OUT was made from. The Makefile includes
# every *.dep of the build directory: a changed header rebuilds exactly the objects that read it (audit 2026-12-24
# SYS-02: with hand-written header lists alone, kernel/errno.h was read by 2,007 objects and rebuilt 49).
# OUT.dep and not gcc's own choice (OUT's suffix replaced by .d): x.o, x.uo, x.po and x.no share a directory.
# A caller that names the file itself (-MF: tools/purecc.sh, and the recipes whose object is not the rule's target,
# the Makefile's DEPTO) keeps its choice; ZENIX_NODEP=1 asks for none (purecc's second step, which assembles what
# the first made).
# The build directory's name is written as $(BUILD) in the file (ZENIX_DEPBASE is its name, from the Makefile), so
# a copy of a build directory (tools/check.sh gives every job one) keeps its dependencies.
out=; dep=; prev=; comp=0
for a in "$@"; do
    case "$prev" in -o) out=$a ;; -MF) dep=$a ;; esac
    case "$a" in -c|-S) [ $comp = 0 ] && comp=1 ;; -M|-MM|-E) comp=2 ;; esac
    prev=$a
done
if [ -n "$dep" ]; then
    "${TOOLPREFIX}gcc" "$@" || exit
elif [ $comp = 1 ] && [ -n "$out" ] && [ -z "$ZENIX_NODEP" ]; then
    dep=$out.dep
    "${TOOLPREFIX}gcc" "$@" -MMD -MP -MF "$dep" || exit
else
    exec "${TOOLPREFIX}gcc" "$@"
fi
if [ -n "$ZENIX_DEPBASE" ] && [ -f "$dep" ]; then
    t=$(<"$dep"); b=$ZENIX_DEPBASE/; n=$'\n'
    t=" ${t//$n/$n }"; t=${t// $b/ \$(BUILD)/}; t=${t//$n /$n}
    printf '%s\n' "${t# }" >"$dep"
fi
exit 0
