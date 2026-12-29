#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Checks that the documentation is in step with the project.
#   tools/docs-check.sh            check the whole tree
#   tools/docs-check.sh --staged   also check what is about to be committed (use as a pre-commit check)
#   tools/docs-check.sh --commit REV   the same check for a commit already made (e.g. after a merge: --commit HEAD)
# Rules (see CLAUDE.md): every program has a manual page in docs/man and a row in docs/commands.md; manual pages
# fit 78 columns; docs/features.md exists; no documentation files outside docs/ (README.md and CLAUDE.md excepted);
# docs/README.md lists every docs/*.md; docs/source-tree.md names every top-level folder and every folder of ports/ and display/; docs/DESIGN.md's index has a row for every decision number cited; README.md's Licence table names every imported work; no private paths or home-network addresses; no merge conflict markers in tracked files; every relative link in README.md and docs/*.md leads to a file; the counts
# the documents state - "N programs", "N commands", "N system calls", "N emulated setups" (the audit, a record of
# its day, excepted) - match the Makefile's UAPPS, the SYS_ numbers in kernel/kernel.h and the matrix configs;
# with --staged, a changed program (zenixboot, the AmigaOS boot program in boot/, too) needs its manual page changed in
# the same commit.
cd "$(dirname "$0")/.." || exit 1
fail=0
# the tree's files: git's list, or in a source archive (no .git: audit 2026-12-24 SYS-12) every file but the build's
if git rev-parse --git-dir >/dev/null 2>&1; then lsfiles() { git ls-files -- "$@"; }
else lsfiles() { local p args=(); for p in "$@"; do case "$p" in \**) args+=(-o -name "$p") ;; */*) args+=(-o -path "./$p") ;; *) args+=(-o -path "./$p") ;; esac; done
         find . \( -path ./build -o -path ./.git \) -prune -o -type f \( "${args[@]:1}" \) -print | sed 's#^\./##' | sort; }
fi
bad() { echo "docs-check: $*"; fail=1; }

progs=$(sed -n '/^UAPPS/,/^UCFLAGS/p' Makefile | tr '\\\n' '  ' | sed 's/UAPPS *:=//; s/UCFLAGS.*//')
for p in $progs; do
    n=$(echo "$p" | sed 's/^mkfs_/mkfs./; s/^fsck_/fsck./')
    [ -f "docs/man/$n.txt" ] || bad "no manual page docs/man/$n.txt for program $p"
    grep -q "man/$n.txt" docs/commands.md || bad "docs/commands.md does not list $n"
done
# the servers in /sbin (SBINAPPS) too: each has its page (audit 2026-11-23 OS-40: zfsd had none)
for p in $(sed -n 's/^SBINAPPS *:= *//p' Makefile); do
    [ -f "docs/man/$p.txt" ] || bad "no manual page docs/man/$p.txt for the server $p"
done
for f in docs/man/*.txt; do
    n=$(basename "$f" .txt)
    grep -q "man/$n.txt" docs/commands.md || bad "docs/commands.md does not link $f"
    awk -v f="$f" 'length($0) > 78 { print "docs-check: " f ":" FNR " is longer than 78 columns"; exit 1 }' "$f" || fail=1
    head -1 "$f" | grep -q "([148])" || bad "$f: first line must look like NAME(1)<tab>Zenix manual (sections 1, 4 devices, 8)"
done
[ -f docs/features.md ] || bad "docs/features.md is missing"
# the gate's own lists: every test named in tools/check.sh has its script (audit 2026-12-24 SYS-01: a name without one
# stopped every full run after its build, unseen for weeks)
lists=$(tools/check.sh --check-lists 2>&1) || bad "tools/check.sh's lists: $lists"
# no instruction a 68060 lacks in Zenix's own assembler files: tools/check-68020-60.sh finds the 64-bit multiply and
# divide in every linked program by their bytes; these five have no such safe pattern (objdump shows them in data
# too), so they are looked for where a person could write one (audit 2026-12-24 SYS-21: none found; imports, the
# 68060 package of user/zine/msp, which emulates them, and the assembler's own test inputs are not looked at)
m60=$(lsfiles '*.S' | grep -v '^user/zine/msp/\|^ports/\|^libc/picolibc/\|^tools/tests/\|^archive/' |
      xargs grep -nwiE '^[[:space:]]*([A-Za-z_.0-9]+:)?[[:space:]]*(movep|cas2|chk2|cmp2|callm|rtm)(\.[bwl])?' 2>/dev/null)
[ -z "$m60" ] || bad "an instruction a 68060 (or anything past a 68020: callm, rtm) does not have: $m60"
# the tests' fixed sleeps do not grow (audit SYS-07; tools/sleep-check.sh)
sl=$(tools/sleep-check.sh 2>&1) || { echo "$sl"; fail=1; }
# no merge conflict markers left in any tracked text file (a conflicted merge was once committed and pushed, 2026-10-27)
for f in $(lsfiles '*.md' '*.txt' '*.c' '*.h' '*.S' '*.sh' '*.py' Makefile); do
    /usr/bin/grep -qE '^(<<<<<<< |>>>>>>> )' "$f" && bad "$f: merge conflict markers"
done

# docs/source-tree.md names every top-level folder in its tree, and every folder of ports/ and of display/ in that
# folder's section (audit 2026-12-24 SYS-08: eleven folders were in no guide)
for d in $(git ls-files | awk -F/ 'NF > 1 { print $1 }' | sort -u); do
    grep -q "^[├└]── $d/ " docs/source-tree.md || bad "docs/source-tree.md's tree does not name the folder $d/"
done
for top in ports display; do
    sec=$(awk -v t="## $top/" 'index($0, t) == 1 { on = 1; next } /^## / { on = 0 } on' docs/source-tree.md)
    for d in $(git ls-files "$top" | awk -F/ 'NF > 2 { print $2 }' | sort -u); do
        echo "$sec" | grep -qF "\`$d/\`" || bad "docs/source-tree.md's section \"$top/\" does not name the folder $top/$d/"
    done
done

# docs/DESIGN.md's index has a row for every decision number: each number cited in the documents, CLAUDE.md, README.md,
# the Makefile, tools/ and Zenix's own sources, and each docs/dNN-*.md file in its number's row (audit 2026-12-24 SYS-08:
# eight numbers were cited and defined nowhere). Not looked at: the audits (docs/audit-*, records of their day),
# other projects' files (upstream/, picolibc, lwIP, BearSSL, Monocypher, OpenSSH, Motorola's packages), archive/, and
# D0 (the 68k's register).
idx=$(sed -n '/^## Index of every decision/,/^## Goal/p' docs/DESIGN.md)
for n in $(git grep -I -ohwE 'D[1-9][0-9]{0,2}' -- . ':!docs/audit-*' ':!archive' ':!ports/*/upstream/*' ':!libc/picolibc' \
        ':!net/lwip' ':!crypto/bearssl' ':!crypto/monocypher' ':!crypto/openssh' ':!user/zine/msp' | sort -u); do
    echo "$idx" | grep -q "^| $n | " ||
        bad "$n is cited ($(git grep -I -lwE "$n" -- . ':!docs/audit-*' ':!archive' | head -3 | tr '\n' ' ')) but docs/DESIGN.md's index has no row for it"
done
for f in docs/d[0-9]*-*.md; do
    b=$(basename "$f"); n=$(echo "$b" | sed 's/^d\([0-9]*\)-.*/\1/')
    echo "$idx" | grep "^| D$n | " | grep -qF "]($b)" || bad "docs/DESIGN.md's index does not name $b in D$n's row"
done

# README.md's "Licence" table names every imported work: each folder of ports/ (but common, Zenix's own layer), of
# crypto/ (but zc, Zenix's own) and libc/picolibc (audit 2026-12-24 SYS-15: 3 of about 20 were named)
lic=$(sed -n '/^## Licence/,$p' README.md)
for d in $(git ls-files ports crypto | awk -F/ 'NF > 2 { print $1 "/" $2 }' | sort -u) libc/picolibc; do
    case "$d" in ports/common|crypto/zc) continue;; esac
    echo "$lic" | grep -qF "\`$d" || bad "README.md's Licence table does not name $d"
done

# no BSD advertising clause in the tree (GPL-2.0-incompatible; audit 2026-12-24 SYS-15: lwIP's pppoe.h, not built, had
# one). The words may stand only here, in the audits, and in NetSurf's about:licence page, which quotes OpenSSL's
# licence as a text (no OpenSSL code is in the tree: the browser's TLS is BearSSL).
adv=$(git grep -I -l 'All advertising materials mentioning' -- . ':!tools/docs-check.sh' ':!docs/audit-*' \
    ':!ports/netsurf/upstream/netsurf/resources/licence.html')
[ -z "$adv" ] || bad "a BSD advertising clause (4-clause licence) in: $adv"

# no private paths or addresses in the public repository (CLAUDE.md; audit 2026-12-24 SYS-16: a NAS's folder layout,
# two home-network addresses and two ~/Projects folders were in it): no NAS volume path, no folder of the PC's
# projects, not the home folder of whoever runs this, and of the home-network range only the usual example net
# 192.168.1.N (192.168.x.y as written stays free). Other projects' files are not looked at.
priv=$(git grep -I -n -E '/volume[0-9]|~/Projects|192\.168\.(0|[2-9][0-9]*|1[0-9]+)\.[0-9]' -- . ':!tools/docs-check.sh' \
    ':!ports/*/upstream/*' ':!libc/picolibc' ':!net/lwip' | cut -c1-120)
[ -z "$priv" ] || bad "a private path or address (use server:/export/NAME, 192.168.1.N): $priv"
[ -z "${HOME:-}" ] || [ "$HOME" = / ] || { priv=$(git grep -I -l -F "$HOME/" | head -5); [ -z "$priv" ] || bad "this PC's home folder is named in: $priv"; }

# docs/README.md is the index of every document
for f in docs/*.md; do
    b=$(basename "$f"); [ "$b" = README.md ] && continue
    grep -q "](${b})" docs/README.md || bad "docs/README.md does not list $b"
done
# every relative link leads to a file (in the documents and the command index)
for f in README.md docs/*.md; do
    d=$(dirname "$f")
    for l in $(grep -o '\]([^)#:]*)' "$f" | sed 's/^](//; s/)$//'); do
        [ -e "$d/$l" ] || bad "$f links to $l, which does not exist"
    done
done
# the counts written in the documents
nprog=$(echo $progs | wc -w)
nsys=$(grep -cE '^#define SYS_[a-z_0-9]+ +[0-9]+' kernel/kernel.h)
nmat=$(lsfiles 'fsuae/*.fs-uae' 'fsuae/matrix/*.fs-uae' | grep -v '^fsuae/tools/\|^fsuae/demo/\|^fsuae/zine/\|^fsuae/fpu/\|^fsuae/ide-speed/' | sed 's#.*/##; s#\.fs-uae$##' | grep -vxc 'mounts\|zroot')
count() {    # count <what> <regex with the number as group 1> <real number>
    for f in README.md docs/*.md; do
        case "$f" in docs/audit-*) continue;; esac
        grep -noE "$2" "$f" | while IFS=: read -r ln m; do
            n=$(echo "$m" | grep -oE '[0-9]+' | head -1)
            [ "$n" = "$3" ] || echo "docs-check: $f:$ln says \"$m\", but there are $3 $1"
        done
    done
}
cnt=$( { count programs '(^|[ (])[0-9]+ programs\b' "$nprog"; count programs '(^|[ (])[0-9]+ commands\b' "$nprog"
         count "system calls" '(^|[ (])[0-9]+ system calls\b' "$nsys"; count setups '(^|[ (])[0-9]+ (emulated )?(machine )?setups\b' "$nmat"; } )
[ -z "$cnt" ] || { echo "$cnt"; fail=1; }

# audit 2026-12-24 SYS-09: a helper is written once (CLAUDE.md "Shared code": libz, never a private copy). The
# tell-tale constant of a copy fails outside the files that keep their own, each for its reason: CRC-32's polynomial
# (boot/demounpack.c the demo floppy's loader, boot code without libz; user/zcrc.c the one and user/libz.h its inline for one small file; user/xfer/zmodem.c CTerm's engine, a byte at a
# time beside its CRC-16) and base64's alphabet
# (user/zenc.c the one; net/ssh/wire.c ssh's strict, bounded pair for key files). Not looked at: the PC's tools and
# test models (tools/) and other people's source (the imports below). After the local-time branch is merged: 146097, the
# days of 400 years, with user/ztz.c the one and kernel/rtcdigits.h the kernel's
once() {    # once <what and where the one is> <the constant> <the files that may hold it, a regex>
    for f in $(git grep -lIiF -e "$2" -- '*.c' '*.h' '*.S' ':!tools/' ':!libc/picolibc/' ':!net/lwip/' ':!crypto/bearssl/' \
               ':!user/miniz/' | grep -vE "^($3)\$|^ports/[^/]*/upstream/"); do
        bad "$f has its own $1"
    done
}
# (user/bench/cpu.c: a benchmark's work stays the same when the library's gets faster, D136)
once "CRC-32: call libz's zcrc32 (user/zcrc.c)" edb88320 'user/zcrc\.c|user/libz\.h|user/xfer/zmodem\.c|boot/demounpack\.c|user/bench/cpu\.c'
once "base64: call libz's zb64enc, zb64dec (user/zenc.c)" 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/' \
     'user/zenc\.c|net/ssh/wire\.c'

# documentation files must live in docs/ (or be file system content / test inputs / archived)
# CLAUDE.md's rules point into these files (moved out of it on 2026-10-28): they must exist and stay named there
for f in docs/decisions.md docs/claims.md docs/frozen-interfaces.md; do
    [ -f "$f" ] || bad "$f is missing (CLAUDE.md points to it)"
    grep -qF "$f" CLAUDE.md || bad "CLAUDE.md no longer names $f"
done
stray=$(lsfiles '*.md' '*.txt' | grep -v '^docs/\|^rootfs/\|^tools/tests/\|^archive/\|^README.md$\|^CLAUDE.md$')
[ -z "$stray" ] || bad "documentation outside docs/: $stray"

if [ "$1" = "--staged" ] || [ "$1" = "--commit" ]; then
    if [ "$1" = "--staged" ]; then range=(--cached); else range=("${2:-HEAD}~1" "${2:-HEAD}"); fi
    changed=$(git diff "${range[@]}" --name-only)
    # DOCS_NO_BEHAVIOUR="reason": the program changes alter no behaviour (a compiler warning, a comment), so no page or
    # feature line needs to change; the reason is printed, so it shows in the log of whoever commits
    if [ -n "${DOCS_NO_BEHAVIOUR:-}" ]; then echo "docs-check: no behaviour change claimed: $DOCS_NO_BEHAVIOUR"; changed=$(echo "$changed" | grep -v '^user/.*\.c$\|^boot/zenixboot'); fi
    for c in $changed; do
        case "$c" in
        user/xfer/*) ;;          # the transfer engine and its file rules (DESIGN D20 5): a library, no page of its own
        user/zpkg/*) ;;          # zpkg's core (DESIGN D22): a library of the coming zpkg, no page of its own yet
        user/wget/*) ;;          # wget's core (DESIGN D21 step 7): a library of the coming wget, no page of its own yet
        user/zine/*) ;;          # ZINE's cores (DESIGN D29 step 1): libraries of the coming zine and its blob, no page of their own
        user/bench/*) ;;         # bench's engine and tests (DESIGN D136): its page is bench.txt
        user/zinstall/*) ;;      # zinstall's parts (DESIGN D35: tables, the boot partition writers): its page is zinstall.txt
        user/*.c)
            b=$(basename "$c" .c); n=$(echo "$b" | sed 's/^mkfs_/mkfs./; s/^fsck_/fsck./')
            case "$b" in libz|ztz|zcrc|zenc|regex|miniz|fsd|pw|clockfile|sha|sha256|zenixfsd|zenixfs_disk|zpkgfmt|zmalloc|zenv|zout|zerrtab|zsig|zpoll|zsock|zhelp|zpw|zpty|cfgfile|libctest|tuitest|sndlib|snddec|modrep|trk|trkmix|medrep|s3mrep|xmrep|tlstrust|tlspipe|zkr|krstore|mailconn|fxconn) continue;; esac     # libraries, servers, the libraries' test programs: no page of their own
            [ "$b" = nfscd ] && n=mount     # an NFS mount's server (D23): described in mount's page
            # a change of the licence line only changes no behaviour
            [ -z "$(git diff "${range[@]}" -U0 -- "$c" | grep '^[-+]' | grep -v '^+++\|^---\|SPDX-License-Identifier')" ] && continue
            echo "$changed" | grep -qx "docs/man/$n.txt" || bad "$c changed but docs/man/$n.txt was not updated in this commit"
            ;;
        boot/zenixboot*)        # an AmigaOS program, not in UAPPS, but a program with a page all the same
            [ -z "$(git diff "${range[@]}" -U0 -- "$c" | grep '^[-+]' | grep -v '^+++\|^---\|SPDX-License-Identifier')" ] && continue
            echo "$changed" | grep -qx "docs/man/zenixboot.txt" || bad "$c changed but docs/man/zenixboot.txt was not updated in this commit"
            ;;
        esac
    done
    # a new program or a changed kernel interface also needs the feature list
    if echo "$changed" | grep -q '^user/.*\.c$\|^kernel/\(kernel\|fsproto\|diskproto\)\.h$'; then
        echo "$changed" | grep -q '^docs/features.md$\|^docs/architecture.md$' ||
            echo "docs-check: warning: programs or kernel interfaces changed; did docs/features.md (or architecture.md) need a line?"
    fi
fi
# the interface headers against the level they were recorded with (D76): said here, not first by the release
m=$(python3 tools/abi.py check 2>&1) || bad "$m"
[ $fail = 0 ] && echo "docs-check: ok"
exit $fail
