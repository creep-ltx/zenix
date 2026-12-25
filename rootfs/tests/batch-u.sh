# SPDX-License-Identifier: GPL-2.0-only
# Audit 2026-12-24, userland: what root's tools do to a tree with links in it, what rm never removes, and the commands
# made faster, checked for the same answers. Run as root by tools/batchu-test.sh; the output is compared with
# tools/tests/batch-u.expected line for line. Everything happens in /tmp/bu.
own() { ls -ld "$1" | awk '{ print $3 }'; }
mod() { ls -ld "$1" | awk '{ print $1 }'; }
B=/tmp/bu; rm -rf $B; mkdir $B; cd $B
# userland-15: chown -R changes nothing through a link
mkdir h h/d out; echo secret > target; echo other > out/f
ln -s $B/target h/lnk; ln -s $B/out h/d/dirlnk; ln -s $B/nothing h/dangling; echo mine > h/d/f
chown -R user h; echo "chownR rc=$? h=$(own h) f=$(own h/d/f) target=$(own target) out=$(own out) outf=$(own out/f)"
chown -R user:users h/lnk; echo "chownR-toplink rc=$? target=$(own target)"
chown user h/lnk; echo "chown-link rc=$? target=$(own target)"; chown root target
chgrp -R users h; echo "chgrpR rc=$? target-group=$(ls -ld target | awk '{ print $4 }')"
# userland-16: rm never removes . .. or /
mkdir -p r/d/e; echo keep > r/keep; cd r/d
rm -r .; echo "rm-dot rc=$?"
rm -r ..; echo "rm-dotdot rc=$?"
rm -rf ./; echo "rm-dotslash rc=$?"
rm -rf e/..; echo "rm-e-dotdot rc=$?"
rm -rf ../../r/d/.; echo "rm-path-dot rc=$?"
cd $B; echo "rm-kept $(cat r/keep) $(ls r/d)"
rm -rf /; echo "rm-root rc=$?"
rm -rf //; echo "rm-root2 rc=$?"
ln -s / rootlnk; rm -rf rootlnk; echo "rm-rootlink rc=$? $([ -d /bin ] && echo bin-there)"
rm -r r/d/e r/.hidden 2>&1; echo "rm-normal rc=$? $(ls r/d | wc -l)"
# cp -r copies links as links, never through them; a tree is not copied into itself; -p and set-id bits
mkdir c c/sub; echo data > c/f; ln -s f c/lf; ln -s sub c/ld; ln -s . c/loop; ln -s $B/target c/abs; ln -s nowhere c/dang
cp -r c c2; echo "cp-r rc=$? lf=$(readlink c2/lf) ld=$(readlink c2/ld) loop=$(readlink c2/loop) abs=$(readlink c2/abs) dang=$(readlink c2/dang) f=$(cat c2/f)"
cp c/lf c3; echo "cp-file-link rc=$? $(cat c3) $(mod c3 | cut -c1)"
cp -r c c/sub/inside; echo "cp-into-itself rc=$?"; ls c/sub | wc -l
echo prog > su1; chown user su1; chmod 4755 su1; cp -p su1 su2; cp su1 su3
echo "cp-p $(mod su2) owner=$(own su2); cp $(mod su3) owner=$(own su3)"
# userland-21: tar x never writes through a link that stood there, and gives set-id bits only with p
mkdir ta ta/d; echo new > ta/d/f; cp su1 ta/s; chmod 6755 ta/s; (cd ta && tar cf ../t.tar d s)
mkdir x victim; echo old > victim/f; ln -s $B/victim x/d
tar xf t.tar -C x; echo "tar-oldlink rc=$? victim=$(cat victim/f) s=$(mod x/s)"
mkdir x2; ln -s $B/victim/f x2/s; tar xf t.tar -C x2; echo "tar-linkname rc=$? victim=$(cat victim/f) s=$(mod x2/s) d=$(cat x2/d/f)"
mkdir x3; tar xpf t.tar -C x3; echo "tar-p rc=$? s=$(mod x3/s) owner=$(own x3/s)"
# userland-13: [ is no file name pattern unless a ] follows
mkdir g; cd g; : > '['; : > a; : > 'x[y'
echo [ a[ [a] x[* '[x' [; [ 1 -lt 2 ] && echo "test-ok"; x=$(echo [); echo "sub=$x"; cd $B
# userland-12: grep's fixed-string path, tail from the end, cmp by blocks: the answers
i=0; while [ $i -lt 300 ]; do echo "line $i of the file, alpha beta. gamma"; i=$((i+1)); done > big
echo "grep $(grep -c 'line 29' big) $(grep -c 'line 29 ' big) $(grep -c 'LINE 29' big) $(grep -ci 'LINE 29' big) $(grep -c 'beta. g' big) $(grep -c 'beta.g' big) $(grep -c 'bet.. g' big) $(grep -cF 'bet.. g' big)"
echo "grep2 $(grep -cw 'line 2' big) $(grep -cx 'line 2' big) $(grep -o 'ine 299' big) $(grep -n 'line 299 ' big | cut -c1-12) $(grep -c '' big) $(grep -cv 'a' big)"
tail -2 big; tail -n 1 big | wc -c; tail -c 7 big; tail -n 0 big | wc -c; tail -400 big | wc -l; tail -n +299 big
printf 'one\ntwo\nthree' > nonl; tail -2 nonl; tail -c 3 nonl; echo; : > empty; tail empty | wc -c; tail -5 < big | head -1; cat big | tail -1
tail -1 big empty | head -3
cp big big2; cmp big big2; echo "cmp-same rc=$?"
sed '250s/alpha/alphA/' big > big3; cmp big big3; echo "cmp-differ rc=$?"
head -c 9000 big > big4; cmp big big4; echo "cmp-eof rc=$?"; cmp big4 big; echo "cmp-eof2 rc=$?"; cat big | cmp - big2; echo "cmp-pipe rc=$?"; cmp empty empty; echo "cmp-empty rc=$?"
# whole files in pieces of 1 KB, then 16 KB (zbigbuf): every size around the pieces' edges comes through whole
cat big big big big > huge; echo "wc $(wc huge | tr -s ' ')"; md5sum huge; sha256sum huge; cat huge | md5sum
mkdir w w2 w3 w4; for n in 0 1 511 512 513 1023 1024 1025 16383 16384 16385 17407 17408 17409 40000; do head -c $n huge > w/$n; done
bad=0; for f in w/*; do n=$(basename $f); [ $(cat $f | wc -c) = $n ] || bad=1; cat $f | cmp - $f || bad=1; cp $f c4; cmp c4 $f || bad=1; done; echo "cat-cp bad=$bad"
tar cf w.tar w; echo "tar-c rc=$? $(wc -c < w.tar)"; tar xf w.tar -C w2; echo "tar-x rc=$?"; tar cf - w | cat | tar xf - -C w3; echo "tar-pipe rc=$?"
bad=0; for f in w/*; do cmp $f w2/$f || bad=1; cmp $f w3/$f || bad=1; done; echo "tar bad=$bad $(tar tf w.tar | wc -l)"
head -c 60000 w.tar | tar xf - -C w4 2>/dev/null; echo "tar-short rc=$?"; head -c 60000 w.tar | tar tf - > /dev/null 2>&1; echo "tar-short-t rc=$?"
cat huge | tee t1 t2 > t3; cmp huge t1 && cmp huge t2 && cmp huge t3 && echo tee-ok
mkdir ro; cat ro > /dev/null 2>&1; echo "cat-dir rc=$?"; cp w/40000 m1; mv m1 m2; cmp m2 w/40000 && [ ! -e m1 ] && echo mv-ok
printf 'a (crash b\n[(]\nc\n' > par; grep -E '(crash' par > /dev/null 2>&1; e=$?
echo "grep-paren $(grep -c '(crash' par) $(grep -c 'crash)*' par) $(grep -c '[(]]' par) $e"
u=$(su user -c 'whoami'); su user -c 'exit 3'; echo "su-c $u $?"
cd /; rm -rf $B
echo batch-u-done
