#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""user/zine/disks.c on the PC: disk images unpacked, hostile ones among them (docs/d138-adf.md 8.3, 8.11)"""
import os, random, shutil, struct, subprocess, sys, tempfile
sys.path.insert(0, 'tools')
from mkdosadf import Adf, ROOT

T = tempfile.mkdtemp(prefix='adf-host-test.')
ok = bad = 0
MAIN = r'''
#include "../../tools/host/dkhost.h"
#include "../../user/zine/disks.h"
int main(int c, char **v)
{
    struct dk_disk d;
    if (!dk_image(v[1])) { puts("no image"); return 3; }
    int r = dk_unpack(v[1], v[2], atoi(v[3]), &d);
    printf("%d %d %s\n", r, d.kind, d.vol);
    return r < 0;
}
'''


def check(name, good, note=''):
    global ok, bad
    print(('PASS ' if good else 'FAIL ') + name + ('' if good else ': ' + str(note)[:300]))
    ok, bad = ok + bool(good), bad + (not good)


n = 0


def unpack(image, first=1):
    """-> (exit status, result line, messages, {path: bytes})"""
    global n
    n += 1
    out = f'{T}/out{n}'
    if isinstance(image, Adf):
        image = image.image()
    if isinstance(image, bytes):
        with open(f'{T}/i{n}.adf', 'wb') as f:
            f.write(image)
        image = f'{T}/i{n}.adf'
    r = subprocess.run([f'{T}/dk', image, out, str(first)], capture_output=True, timeout=60)
    got = {}
    for top, ds, fs in os.walk(out):
        for d in ds:
            got[os.path.relpath(os.path.join(top, d), out) + '/'] = None
        for f in fs:
            p = os.path.join(top, f)
            with open(p, 'rb') as h:
                got[os.path.relpath(p, out)] = h.read()
    return r.returncode, r.stdout.decode().strip(), r.stderr.decode(errors='replace'), got


KEEP = r'''
#include "../../tools/host/dkhost.h"
#include "../../user/zine/zvol.h"
#include "../../user/zine/disks.h"
int main(int c, char **v)
{
    static unsigned char raw[1 << 20];
    int fd = open(v[2], 0), n = read(fd, raw, sizeof raw);
    struct zv_hdr h = { 0 };
    struct dk_set s = { .n = 2 };
    unsigned at = (sizeof h + 3) & ~3u;
    unsigned char *b = malloc(at + n);          /* (exactly as long as it says: ASAN sees a byte too many) */
    h.nsave = atoi(v[3]);
    struct zv_img img[ZV_MAXDISK] = { { 0 } };
    if (c > 4)                                  /* the records are two images of 512 bytes instead: which were written to */
        h.dirty = atoi(v[4]), img[0].off = at, img[1].off = at + 512, img[0].size = img[1].size = 512;
    memcpy(b, &h, sizeof h), memcpy(b + at, raw, n);
    printf("%d\n", dk_keep(v[1], &s, b, at + n, img));
    free(b);
    return 0;
}
'''


def rec(disk, kind, name, data=b'', nlen=None, size=None):
    r = struct.pack('=HHII', disk, kind, len(name) if nlen is None else nlen, len(data) if size is None else size) + name + data
    return r + bytes(-len(r) % 4)


def keep_test():
    """what a program wrote put into the set's folders (dksave.c, 8.6), records no program of ours would leave among them"""
    os.makedirs(f'{T}/k/l')
    with open(f'{T}/k/l/main.c', 'w') as f:
        f.write(KEEP.replace('../../', os.getcwd() + '/'))
    r = subprocess.run(['gcc', '-D_GNU_SOURCE', '-DDKHOST', '-Wall', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover',
                        f'{T}/k/l/main.c', 'user/zine/dksave.c', 'user/zine/zvol.c', '-o', f'{T}/keep'], capture_output=True, text=True)
    check('dksave.c builds', r.returncode == 0 and 'warning' not in r.stderr, r.stderr)
    if r.returncode:
        return
    s = f'{T}/set'

    def fresh():
        shutil.rmtree(s, ignore_errors=True)
        os.makedirs(f'{s}/1/Sub'); os.makedirs(f'{s}/2')
        for p, d in (('1/Old', b'old'), ('1/Sub/x', b'x'), ('2/r\xe4ka', b'two'), ('outside', b'safe')):
            with open(f'{s}/{p}', 'wb') as f:
                f.write(d)
        os.chmod(f'{s}/1/Old', 0o755)
        os.symlink('../outside', f'{s}/1/link'); os.symlink('..', f'{s}/1/up')

    def tree():
        out = {}
        for top, ds, fs in os.walk(s):
            for f in fs:
                p = os.path.join(top, f)
                out[os.path.relpath(p, s)] = os.readlink(p) if os.path.islink(p) else open(p, 'rb').read()
            for d in ds:
                out[os.path.relpath(os.path.join(top, d), s) + '/'] = None
        return out

    def keep(recs, count=None):
        with open(f'{T}/recs', 'wb') as f:
            f.write(b''.join(recs))
        r = subprocess.run([f'{T}/keep', s, f'{T}/recs', str(len(recs) if count is None else count)], capture_output=True, timeout=60)
        return r.returncode, r.stdout.decode().strip().split('\n')[-1], r.stderr.decode(errors='replace')

    fresh()
    want = tree()
    want.update({'1/Old': b'new', '1/New/': None, '1/New/a': b'1', '2/räka': b'22', '1/empty': b''})
    del want['1/Sub/x']
    r = keep([rec(0, 1, b'NEW/a', b'1'), rec(0, 1, b'OLD', b'new'), rec(0, 3, b'New'), rec(0, 2, b'sub/X'), rec(1, 1, b'R\xc4KA', b'22'),
              rec(0, 1, b'empty')])
    check('written, replaced without regard to case, a new folder, deleted', r[:2] == (0, '6') and tree() == want, (r, tree()))
    check('a replaced file keeps its mode', os.stat(f'{s}/1/Old').st_mode & 0o777 == 0o755)
    fresh()
    was = tree()
    hostile = [rec(0, 1, p, b'evil') for p in (b'../outside', b'..', b'.', b'', b'/x', b'Sub//x', b'Sub/', b'link', b'up/outside', b'up/1/Old', b'a:b',
               b'x\0y', b'nofolder/x', b'Sub', b'Old/x', b'a' * 199 + b'/b', b'a\ny')] + \
              [rec(7, 1, b'x', b'evil'), rec(2, 1, b'x', b'evil'), rec(0, 2, b'Sub'), rec(0, 2, b'link'), rec(0, 2, b'../outside'), rec(0, 3, b'link')]
    lone = [keep([h]) for h in hostile]
    check(f'{len(hostile)} hostile names: refused, nothing changed', all(r[:2] == (0, '-1') for r in lone) and tree() == was,
          ([i for i, r in enumerate(lone) if r[:2] != (0, '-1')], tree()))
    lone = [keep([h]) for h in (rec(0, 1, b'x', b'1', nlen=0xFFFFFFF0), rec(0, 1, b'x', b'1', size=0xFFFFFFFF), rec(0, 9, b'x', b'1'),
                                rec(0, 0, b'x', b'1'), b'ab', rec(0, 1, b'x', b'1', size=5000))] + [keep([], 0xFFFFFFF), keep([rec(0, 1, b'')], 3)]
    check('lengths, kinds and counts past the end: refused', all(r[:2] == (0, '-1') for r in lone) and tree() == was, (lone, tree()))
    def images(dirty, *there):
        fresh()
        for n, size in there:
            with open(f'{s}/{n}.adf', 'wb') as f:
                f.write(b'-' * size)
        with open(f'{T}/recs', 'wb') as f:
            f.write(b'A' * 512 + b'B' * 512)
        r = subprocess.run([f'{T}/keep', s, f'{T}/recs', '0', str(dirty)], capture_output=True, timeout=60)
        return r.returncode, r.stdout.decode().strip().split('\n')[-1], [open(f'{s}/{n}.adf', 'rb').read() for n, _ in there]
    r = images(2, (1, 512), (2, 512))
    check('an image written on goes back to its own file, the other stays', r == (0, '1', [b'-' * 512, b'B' * 512]), r)
    r = images(3, (1, 500), (2, 512))
    check('an image of another size now is not replaced', r == (0, '-1', [b'-' * 500, b'B' * 512]), r)
    r = images(0xFFFFFFF0 - (1 << 32), (1, 512), (2, 512))
    check('images of disks the set has not: nothing', r == (0, '0', [b'-' * 512, b'-' * 512]), r)
    fresh()
    rnd = random.Random(7)
    base = b''.join([rec(0, 1, b'NEW/a', b'1' * 50), rec(0, 3, b'New'), rec(1, 2, b'x'), rec(0, 1, b'Old', b'n')])
    fine = 0
    for i in range(400):
        b = bytearray(base)
        for _ in range(rnd.randint(1, 6)):
            b[rnd.randrange(len(b))] = rnd.choice((0, 1, 2, 3, 46, 47, 255, rnd.randrange(256)))
        fine += keep([bytes(b)], 4)[0] == 0
    check('400 damaged records: no fault, nothing outside', fine == 400 and open(f'{s}/outside', 'rb').read() == b'safe' and
          sorted(os.listdir(s)) == ['1', '2', 'outside'], fine)


def main():
    core = 'ports/ahiru/upstream/core'
    os.makedirs(f'{T}/a/b')
    with open(f'{T}/a/b/main.c', 'w') as f:
        f.write(MAIN.replace('../../', os.getcwd() + '/'))
    keep_test()
    r = subprocess.run(['gcc', '-D_GNU_SOURCE', '-DDKHOST', '-Wall', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover', f'-I{core}',
                        f'{T}/a/b/main.c', 'user/zine/disks.c', f'{core}/adf.c', '-o', f'{T}/dk'], capture_output=True, text=True)
    check('it builds', r.returncode == 0 and 'warning' not in r.stderr, r.stderr)
    if r.returncode:
        return
    big = random.Random(1).randbytes(100000)
    for ffs in (True, False):
        k = 'FFS' if ffs else 'OFS'
        a = Adf('Game Disk 1', ffs)
        a.dir('s')
        a.file('s/Startup-Sequence', b'game\n')
        a.dir('data')
        a.dir('data/deep')
        a.file('data/deep/big', big)
        a.file('data/empty', b'')
        a.file('r\xe4ksm\xf6rg\xe5s', b'food')
        a.file('locked', b'x', prot=0xF)
        rc, line, err, got = unpack(a)
        check(f'{k}: its name and kind', rc == 0 and line == '0 1 Game Disk 1', (rc, line, err))
        check(f'{k}: the files', got == {'s/': None, 's/Startup-Sequence': b'game\n', 'data/': None, 'data/deep/': None,
              'data/deep/big': big, 'data/empty': b'', 'räksmörgås': b'food', 'locked': b'x'} and not err, (list(got), err))
        st = os.stat(f'{T}/out{n}/locked')
        check(f'{k}: the owner may always read and write', st.st_mode & 0o777 == 0o644, oct(st.st_mode))
        check(f'{k}: the date', int(st.st_mtime) == 252460800 + 17000 * 86400 + 600 * 60 + 2, st.st_mtime)
    a = Adf('Loader', boot='own')
    a.dir('s'); a.file('s/startup-sequence', b'x\n')
    check('a boot block of its own keeps the image', unpack(a)[1] == '0 3 Loader')
    a = Adf('NoStart', boot='none')
    a.file('x', b'x')
    check('disk 1 without a startup-sequence keeps the image', unpack(a)[1] == '0 3 NoStart')
    check('disk 2 without one does not', unpack(a, 0)[1] == '0 1 NoStart')
    r = unpack(b'\x60\x02' + bytes(901118))
    check('no file system: the image only', r[1] == '0 2' and not r[3], r)
    check('another size is no image', unpack(bytes(900000))[0] == 3)
    # names and links
    a = Adf('Bad')
    a.dir('s'); a.file('s/startup-sequence', b'x\n')
    for i, nm in enumerate((b'..', b'.', b'a\x9bb')):
        a.file(('', nm), b'out %d' % i)
    a.dir('evil', b'..')
    a.file(('evil', b'esc'), b'!')
    a.link('up', a.dirs['s'], True)
    a.link('soft', a.dirs['s'], True)
    rc, line, err, got = unpack(a)
    check('names that lead outside and links to folders are left out', rc == 0 and set(got) == {'s/', 's/startup-sequence'} and
          err.count('left out') == 6 and not os.path.exists(f'{T}/esc'), (line, err, list(got)))
    # blocks many files share: a bomb
    a = Adf('Bomb')
    ptr = a.file('f0', bytes(400000))
    for i in range(1, 30):
        a.file(f'f{i}', bytes(400000), blocks=ptr)
    rc, line, err, got = unpack(a)
    check('files that share their blocks stop at twice the disk', line == '0 2' and not got, (line, err))
    # too deep, too many
    a = Adf('Deep'); p = ''
    for i in range(12):
        p += ('/' if p else '') + 'd'
        a.dir(p)
    rc, line, err, got = unpack(a, 0)
    check('eight folders deep at most', rc == 0 and len(got) == 7 and 'too many folders' in err, (line, err, got))
    # a chain that comes back, a folder that is its own child
    a = Adf('Loop'); q = a.dir('d')
    struct.pack_into('>I', a.b[q], 496, q)
    rc, line, err, got = unpack(a, 0)
    check('a chain in a ring is a damaged disk', line == '0 2' and not got, (line, err))
    a = Adf('Hurt'); a.file('good', b'g'); a.dir('d'); a.file('d/also', b'a')
    pt = a.file('bad', bytes(9000))
    h = [i for i, b in a.b.items() if b[432:436] == b'\x03bad'][0]
    struct.pack_into('>I', a.b[h], 300, 5000)
    rc, line, err, got = unpack(a, 0)
    check('one bad file costs that file, and the image is kept', line == '0 3 Hurt' and got == {'good': b'g', 'd/': None, 'd/also': b'a'} and
          'bad left out: damaged' in err, (line, err, got))
    a = Adf('Self'); q = a.dir('d')
    struct.pack_into('>I', a.b[q], 500, q); struct.pack_into('>I', a.b[q], 24, q)
    rc, line, err, got = unpack(a, 0)
    check('a folder that is its own child ends', rc == 0 and len(got) <= 8, (line, err))
    # random damage: never a crash, never anything outside
    a = Adf('Fuzz')
    a.dir('s'); a.file('s/startup-sequence', b'x\n'); a.dir('a'); a.file('a/b', big[:50000]); a.file('c', big[:3000])
    im, rnd, worst = a.image(), random.Random(7), ''
    used = sorted(a.heads())
    for i in range(400):
        b = bytearray(im)
        for _ in range(rnd.randint(1, 6)):
            o = rnd.choice(used) * 512 + 4 * rnd.randrange(128)
            struct.pack_into('>I', b, o, rnd.choice((0, ROOT, rnd.choice(used), rnd.randrange(1800), rnd.getrandbits(32))))
        rc, line, err, got = unpack(bytes(b))
        if rc not in (0,) or 'ERROR' in err or 'runtime error' in err:
            worst = f'round {i}: {rc} {err}'
            break
        shutil.rmtree(f'{T}/out{n}', ignore_errors=True)
        os.unlink(f'{T}/i{n}.adf')
    check('400 damaged disks', not worst, worst)


def names():                            # user/zine/dkname.c: what the images' names say
    with open(f'{T}/nm.c', 'w') as f:
        f.write('#include "dkhost.h"\n#include "../../user/zine/dkname.h"\nint main(int c, char **v) { char o[32]; (void)c;\n'
                ' dk_name(v[1], o, sizeof o, atoi(v[3])); int d = dk_order(v[1], v[2]);\n'
                ' printf("%s|%d|%d", o, dk_mates(v[1], v[2]), (d > 0) - (d < 0)); return 0; }\n')
    r = subprocess.run(['gcc', '-D_GNU_SOURCE', '-DDKHOST', '-Wall', '-Wextra', '-fsanitize=address,undefined', '-fno-sanitize-recover', '-Itools/host',
                        f'{T}/nm.c', 'user/zine/dkname.c', '-o', f'{T}/nm'], capture_output=True, text=True)
    check('dkname.c builds', not r.returncode and not r.stderr, r.stderr)
    for a, b, n, want in (
            ('/x (1)/Monkey Island (1990)(Lucas)(Disk 1 of 4).adf', 'Monkey Island (1990)(Lucas)(Disk 2 of 4).adf', 4, 'Monkey Island|1|-1'),
            ('superfrog2.adf', 'SuperFrog10.adf', 4, 'superfrog|1|-1'), ('Hoi_Saga-Disk1.adf', 'Hoi_Saga-Disk2.ADF', 3, 'Hoi Saga|1|-1'),
            ('Game b.adf', 'Game a.adf', 2, 'Game|1|1'), ('GameDiskA.adf', 'GameDiskB.adf', 2, 'Game|1|-1'), ('Turrican 2.adf', 'x', 1, 'Turrican 2|0|-1'),
            ('state of the art.adf', 'state of the ark.adf', 2, 'state of the art|0|1'), ('M (1990)(Disk 1).adf', 'M (1991)(Disk 1).adf', 2, 'M|0|-1'),
            ('G v1.0 x.adf', 'G v1.1 x.adf', 1, 'G v1.0 x|0|-1'), ('a.adf', 'a.adf', 2, 'a|0|0'), ('Disk1.adf', 'Disk2.adf', 2, 'Disk|1|-1'),
            ('', '1', 2, '|0|-1'), ('1', '2', 2, '1|0|-1'), ('((((.adf', '.adf', 2, '|0|-1'), ('disk', 'disk', 2, 'disk|0|0'),
            ('a very long name of a game that never seems to end 1.adf', 'q', 1, 'a very long name of a game tha|0|-1')):
        r = subprocess.run([f'{T}/nm', a, b, str(n)], capture_output=True, text=True)
        check(f'the name {a!r} beside {b!r}', r.stdout == want and not r.stderr, f'{r.stdout} {r.stderr[:300]}')


try:
    main()
    names()
finally:
    shutil.rmtree(T, ignore_errors=True)
print(f'adf-host-test: {ok} passed, {bad} failed')
sys.exit(bad != 0)
