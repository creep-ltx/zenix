#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The system interface level (DESIGN D76, docs/d76-updates.md section 2.2).

  abi.py check     0 when kernel/abi.sum names kernel/version.h's ZENIX_ABI and the interface headers' checksum;
                   1 (said) when the headers changed and the level was not raised, or the two disagree
  abi.py update    writes kernel/abi.sum for the current headers; refused when they changed and ZENIX_ABI is still
                   the level abi.sum names (raise it first: never lowered)
  abi.py level     prints ZENIX_ABI

The interface: what a package outside the base group uses of the system (kernel and base group): user/usys.h, the
kernel headers programs include, the C library's own headers. Comments and spacing do not count, so a comment edit
needs no new level; any other change does (conservative: a new constant nobody uses yet also raises it, which only
makes the packages of that release wait for its system once)."""
import hashlib
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SUM = os.path.join(ROOT, "kernel", "abi.sum")
KERNEL_HEADERS = ["cardproto.h", "chipsproto.h", "cwidth.h", "dbgproto.h", "diskproto.h", "errno.h", "ext2.h",
                  "fsperm.h", "fsproto.h", "hwinfo.h", "keymapproto.h", "netproto.h", "shebang.h", "udirx.h", "zine.h"]


def files():
    out = ["user/usys.h"] + ["kernel/" + h for h in KERNEL_HEADERS]
    inc = os.path.join(ROOT, "libc", "zenix", "include")
    for d, _, fs in os.walk(inc):
        out += [os.path.relpath(os.path.join(d, f), ROOT) for f in fs if f.endswith(".h")]
    return sorted(out)


def normal(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    return " ".join(text.split())


def digest():
    h = hashlib.sha256()
    for f in files():
        h.update(f.encode() + b"\0" + normal(open(os.path.join(ROOT, f), encoding="latin-1").read()).encode() + b"\0")
    return h.hexdigest()


def level():
    t = open(os.path.join(ROOT, "kernel", "version.h")).read()
    return int(re.search(r"#define ZENIX_ABI (\d+)u", t).group(1))


def recorded():
    try:
        w = open(SUM).read().split()
        if len(w) == 4 and w[0] == "zenixabi" and w[1] == "1":
            return int(w[2]), w[3]
    except (OSError, ValueError):
        pass
    return None, None


def check():
    lv, sha = recorded()
    cur, d = level(), digest()
    if lv is None:
        return "kernel/abi.sum is missing or damaged: tools/abi.py update"
    if cur < lv:
        return "ZENIX_ABI (%d) is below kernel/abi.sum's level %d: the level is never lowered" % (cur, lv)
    if cur == lv and d != sha:
        return ("the system interface changed (user/usys.h, the kernel headers programs include, the C library's "
                "headers) and ZENIX_ABI is still %d: raise it to %d in kernel/version.h, then tools/abi.py update"
                % (cur, cur + 1))
    if cur > lv:
        return "ZENIX_ABI is %d, kernel/abi.sum says %d: tools/abi.py update" % (cur, lv)
    return None


def main(a):
    if a == ["level"]:
        print(level())
        return 0
    if a == ["check"]:
        why = check()
        if why:
            print("abi: " + why)
            return 1
        print("abi: level %d, the interface as recorded" % level())
        return 0
    if a == ["update"]:
        lv, sha = recorded()
        cur, d = level(), digest()
        if lv is not None and (cur < lv or (cur == lv and d != sha)):
            print("abi: " + check())
            return 1
        open(SUM, "w").write("zenixabi 1 %d %s\n" % (cur, d))
        print("abi: kernel/abi.sum: level %d" % cur)
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
