# SPDX-License-Identifier: GPL-2.0-only
# Audit batch E: the shell and command fixes, run by tools/cmds2-test.sh (output compared with tools/tests/batch-e.expected)
# The loops run in flat memory: each round gives its arena space back (a 1000-character case subject used to leak ~3 KB a round)
T=/tmp/batch-e.t; rm -rf $T; mkdir -p $T     # this script's own scratch folder, emptied first: repeatable
big=xxxxxxxxxx; big=$big$big$big$big$big$big$big$big$big$big; big=$big$big$big$big$big$big$big$big$big$big
i=0; while [ $i -lt 400 ]; do case "$big" in x*) ;; esac; i=$((i+1)); done; echo "while-flat i=$i"
n=0; for w in $(seq 1 400); do case "$big" in y*) ;; *) n=$((n+1));; esac; done; echo "for-flat n=$n"
# no silent caps: arguments, glob matches, words, pipeline stages, for items, xargs
echo $(seq 1 200) | wc -w
/bin/echo $(seq 1 250) | wc -w
seq 1 600 | xargs | wc -w
echo 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59 60 61 62 63 64 65 66 67 68 69 70 | wc -w
mkdir $T/be; cd $T/be; for i in $(seq 1 150); do : > f$i; done; echo * | wc -w; rm *; ls | wc -l; cd /
echo a | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat | wc -c
# expansions and builtins
v=abcdef; echo "sub=${v:1:-2}"
echo "${v:4:-5}"; echo "neg-st=$?"
set -- a b c d e f g h i j k l; echo "ten=${10} eleven=${11}"
shift -1; echo "shift-st=$?"
shift 2; echo "after-shift=$1 $#"
f() { local x=inner; echo "in=$x"; }; x=outer; f; echo "out=$x"
g() { local y; y=set; }; unset y; g; echo "y=[${y-unset}]"
local z=1; echo "local-st=$?"
setter() { set -- p q r; }; setter; echo "pos=$1"
set -- $(echo one two three); i=0; while [ $i -lt 5 ]; do case x in x) ;; esac; i=$((i+1)); done; echo "kept=$1 $3"
echo swap 3>&1 1>&2 2>&3; echo y >&3; echo "fd3-st=$?"
alias a1=b1; alias b1=a1; a1; echo "alias-st=$?"
o=; c=; i=0; while [ $i -lt 700 ]; do o="($o"; c="$c)"; i=$((i+1)); done
eval "echo \$(( $o 1 $c ))"; echo "arith-st=$?"; echo "arith=$(( (2+3)*4 ))"
sh -c 'cat <<E1 <<E2 <<E3 <<E4 <<E5 <<E6 <<E7 <<E8 <<E9
h1
E1
h2
E2
h3
E3
h4
E4
h5
E5
h6
E6
h7
E7
h8
E8
h9
E9
'; echo "hd-st=$?"
# commands
printf 'a b\n' | xargs -I '' echo x; echo "xargs-I-st=$?"
mkdir -p $T/d1/s $T/d2/s; echo same > $T/d1/s/f; echo same > $T/d2/s/f; echo one > $T/d1/g; echo two > $T/d2/g
diff -r $T/d1 $T/d2; echo "diff-st=$?"
timeout 3 watch -n 1 echo $(seq 1 150) > /dev/null; echo "watch-st=$?"
cd $T; mkdir tt; echo data > tt/a; tar cf $T/t.tar tt; tar tf $T/t.tar; echo "tar-t=$?"
echo X > $T/x1; dd if=$T/x1 of=$T/t.tar bs=1 seek=100 count=1 > /dev/null 2>&1; tar tf $T/t.tar; echo "tar-bad=$?"
tar cf $T/t2.tar tt; head -c 700 $T/t2.tar > $T/short.tar; mkdir $T/tx; tar xf $T/short.tar -C $T/tx; echo "tar-short=$?"; cd /
expr file.txt : '.*\.\(.*\)'; expr abc : 'a.'; expr abc : 'x'; echo "expr-st=$?"
# (a copy of printenv, a program of its own: a copy of a box command under another name is no command, DESIGN D25)
mkdir $T/pb; cp /bin/printenv $T/pb/myprint; chmod 755 $T/pb/myprint
X=found PATH=$T/pb:/bin find $T/pb -name myprint -exec myprint X ';'
X=timeout-found PATH=$T/pb:/bin timeout 5 myprint X
echo x | X=xargs-found PATH=$T/pb:/bin xargs myprint X
printf 'b\na\n' | sort -; printf 'd\nc\n' | sort -- -
echo hello | grep -H hell -
grep x /nonexistent; echo "grep-st=$?"
mkdir -p $T/m1/d $T/m2; echo moved > $T/m1/d/f; mv $T/m1/d $T/m2/; cat $T/m2/d/f; ls $T/m1 | wc -l
ln $T/m2 $T/hard; echo "ln-dir=$?"       # a hard link to a directory: refused, with the reason
# audit G3: a process killed while it reads closes its file once (a nested exit closed it twice and leaked one of the
# 64 file slots per kill: about 60 kills ran the system out of files). 1000 KB keeps cat reading for about 3.5 s in
# FS-UAE, well past the kill at 1 s; the 3000 KB of before no longer fitted on the grown 8 MB root (2026-11-04)
dd if=/dev/zero of=$T/big bs=1024 count=1000 > /dev/null 2>&1 || echo "dd: the reader's file does not fit on the disk"
for i in $(seq 1 70); do cat $T/big > /dev/null & sleep 1; kill $!; wait; done
echo after-kills > $T/g3; cat $T/g3
# a single command too big for memory says so and ends that shell (status 2), never a silent cut (the shell's arena
# grows on demand: here a command substitution that never ends)
sh -c 'x=$(yes 0123456789012345678901234567890123456789)' 2>&1; echo "huge-st=$?"
# "$@" with no parameters is no argument at all (it was one empty argument: make "$@" made the target "")
set --; n=0; for a in "$@"; do n=$((n+1)); done; echo "empty-at=$n"
set -- x; n=0; for a in "$@" "$@"; do n=$((n+1)); done; echo "two-at=$n"
set --; for a in "$*"; do n=1; done; echo "star=$n"
set -- p q; set -- "x$@"; echo "xat=$# $1"
set --; echo "[$@]" "a$@" ""
# find -delete removes what matches, never an empty directory that does not (2026-12-29)
mkdir -p $T/fd/keep $T/fd/a.bak $T/fd/sub; echo x > $T/fd/sub/b.bak; echo x > $T/fd/sub/c
find $T/fd -name '*.bak' -delete; echo "fd=$? $(find $T/fd | sort | sed "s#$T/##" | tr '\n' ' ')"; rm -r $T/fd
# sed -i keeps the file's mode, and on a full disk the file (2026-12-29)
seq 1 9000 > $T/si; chmod 640 $T/si; sed -i 's/^1$/one/' $T/si; echo "si=$? $(head -n 1 $T/si) $(ls -l $T/si | cut -c1-10)"
dd if=/dev/zero of=$T/fill bs=1024 count=300000 > /dev/null 2>&1; sed -i 's/.*/&&&&&&&&/' $T/si > /dev/null 2>&1
echo "si=$? $(wc -l < $T/si | tr -d ' ') $(head -n 1 $T/si) $(ls $T | grep -c sedtmp)"; rm $T/fill $T/si
# the shell says what does not fit, and read takes a line of any length (2026-12-29)
i=0; while [ $i -lt 60 ]; do eval "ff$i() { :; }"; i=$((i+1)); done 2>&1 | head -n 1 | cut -d: -f1,3
head -c 3000 /dev/zero | tr '\0' 'k' > $T/ll; read l < $T/ll; echo "read=${#l}"; rm $T/ll
printf 'a\0b\n' | tr '\0\142' '\n\103' | tr '\n' .; echo
echo batch-e-done
