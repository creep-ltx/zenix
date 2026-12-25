#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""The picolibc licence notice cut to the files Zenix vendors (libc/picolibc).

usage: picolibc-notice.py PICOLIBC_DIR OUT

COPYING.picolibc is Debian's copyright file for all of picolibc: 400 "Files:" stanzas, most for other
machines' headers, tests and scripts that are not in libc/picolibc. A binary carries the notices of the code
that is in it, so this keeps the header, every stanza with a file that is in the vendored tree (or a pattern
matching one), and the licence texts those stanzas name. Used for /usr/share/licenses/picolibc on every image
(tools/mkroot.sh) and in the base package (tools/mkzup.py).

What the licences ask (libc/picolibc holds only the files Zenix builds, libc/picolibc/README): the BSD 2- and
3-clause texts, the University of California's and the older permissive ones all say, in these or like words,
"Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
following disclaimer in the documentation and/or other materials provided with the distribution". So the notices
of the files that are in the binaries must travel with them, once, in any readable form; the notices of the 254
stanzas for files Zenix does not have (other machines' code, tests, scripts) need not. The notice stays in the
base package, not a separate one: the kernel's width tables come from picolibc's (tools/mkconfont.py), and a
base-only system may get any program linked with the library later. Ryu's files (Apache-2.0 or Boost-1.0, the
user's choice) are used under Boost-1.0, which asks nothing of machine-executable copies; their stanza is kept all
the same. The whole list stays in the source tree as libc/picolibc/COPYING.picolibc.
"""
import glob
import os
import re
import sys


def main() -> None:
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    root, out = sys.argv[1:3]
    stanzas = open(os.path.join(root, "COPYING.picolibc"), encoding="utf-8").read().strip("\n").split("\n\n")
    kept, lic_used, lic_text = [], set(), {}
    for s in stanzas:
        if s.startswith("License:"):
            lic_text[s.split("\n")[0][8:].strip()] = s
        elif s.startswith("Files:"):
            lines = s.split("\n")
            paths = [lines[0][6:].strip()]
            for l in lines[1:]:
                if not l.startswith(" "):
                    break
                paths.append(l.strip())
            if any(p == "*" or glob.glob(os.path.join(root, p)) for p in paths if p):
                kept.append(s)
                m = re.search(r"^License:(.*)$", s, re.M)
                lic_used.update(re.split(r"\s+(?:and|or)\s+", m.group(1).strip()) if m else [])
        else:
            kept.append(s)
            m = re.search(r"^License:(.*)$", s, re.M)
            lic_used.update(re.split(r"\s+(?:and|or)\s+", m.group(1).strip()) if m else [])
    missing = [n for n in lic_used if n not in lic_text]
    if missing:
        sys.exit(f"picolibc-notice.py: licence text not found: {missing}")
    texts = [lic_text[n] for n in sorted(lic_used)]
    open(out, "w", encoding="utf-8").write("\n\n".join(kept + texts) + "\n")


if __name__ == "__main__":
    main()
