#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The build switches of a build directory (the Makefile runs this when it is read; audit 2026-12-24 SYS-04/SYS-20).

    tools/swcheck.py BUILD NAME=VALUE...

The Makefile's switches (DIWV, GFXDEPTH, CARDTEST, DIAG, UDIAG, ZVNUM, ZVSTR, FPU, RELEASE) reach the compiler as -D
options, which make does not track: a build directory made with one value kept its old objects under another, so
the rule was "a build directory of its own", and every test that needs DIWV=0x38 built the whole system from
nothing. Now BUILD/.switches records the values, and when one differs:
  - DIWV, GFXDEPTH, CARDTEST, DIAG, UDIAG: the objects that can see the changed macro are made old (their time set
    to 1970, so make rebuilds them; deleting them does nothing, the Makefile's .SECONDARY lets a missing object
    pass): those whose source or headers (the compiler's own list, OBJECT.dep, tools/depcc.sh) hold the macro's name;
  - ZVNUM, ZVSTR, FPU, RELEASE (they also change what scripts write, the libraries linked, the keys): refused, with
    one line that says so. A build directory of its own, or make clean.
Prints nothing when all is well; a line on stdout is an error the Makefile stops with."""
import os, re, sys

MACROS = {"DIWV": ["DIW_V"], "GFXDEPTH": ["GFX_DEPTH"], "CARDTEST": ["CARD_TEST"]}
FREE = ("DIAG", "UDIAG")                      # their values are -DNAME[=VALUE] options
REFUSED = ("ZVNUM", "ZVSTR", "FPU", "RELEASE")


def names(value):
    return set(re.findall(r"-D\s*([A-Za-z_][A-Za-z_0-9]*)", value))


def main():
    build = sys.argv[1]
    now = dict(a.split("=", 1) for a in sys.argv[2:])
    path = os.path.join(build, ".switches")
    try:
        with open(path) as f:
            old = dict(l.rstrip("\n").split("=", 1) for l in f if "=" in l)
    except OSError:
        old = None
    text = "".join("%s=%s\n" % kv for kv in sorted(now.items()))
    if old is None:                           # a new directory (or one from before this file): its values from now on
        os.makedirs(build, exist_ok=True)
        with open(path, "w") as f:
            f.write(text)
        return
    changed = [k for k in now if now[k] != old.get(k, "")]
    if not changed:
        return
    for k in changed:
        if k in REFUSED:
            print("%s was made with %s=%s, not %s=%s: use a build directory of its own (BUILD=...) or make clean"
                  % (build, k, old.get(k, ""), k, now[k]))
            return
    macros = set()
    for k in changed:
        if k in FREE:
            a, b = names(old.get(k, "")), names(now[k])
            macros |= (a | b) if (a | b) else set()
        else:
            macros |= set(MACROS.get(k, []))
    word = re.compile(r"\b(%s)\b" % "|".join(sorted(map(re.escape, macros)))) if macros else None
    seen = {}

    def holds(fn):
        r = seen.get(fn)
        if r is None:
            try:
                with open(fn, errors="replace") as f:
                    r = bool(word.search(f.read()))
            except OSError:
                r = True                      # a header that is gone: rebuild to be sure
            seen[fn] = r
        return r

    gone = 0
    if word:
        for d, _, files in os.walk(build):
            for fn in files:
                if not fn.endswith(".dep"):
                    continue
                dep = os.path.join(d, fn)
                try:
                    with open(dep) as f:
                        rule = f.read().replace("\\\n", " ").split("\n", 1)[0]
                except OSError:
                    continue
                if ":" not in rule:
                    continue
                target, srcs = rule.split(":", 1)
                srcs = [s.replace("$(BUILD)", build) for s in srcs.split()]
                if not any(holds(s) for s in srcs):
                    continue
                for victim in {target.strip().replace("$(BUILD)", build), dep[:-4]}:
                    try:
                        os.utime(victim, (1, 1)); gone += 1
                    except OSError:
                        pass
    with open(path, "w") as f:
        f.write(text)
    sys.stderr.write("swcheck: %s: %s changed, %d objects will be rebuilt\n"
                     % (build, ", ".join("%s (%s -> %s)" % (k, old.get(k, "") or "unset", now[k] or "unset")
                                         for k in changed), gone))


main()
