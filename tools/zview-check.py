#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""zenith-view's checks (tools/zview-test.sh, DESIGN D70 stage 10): the pretend card's dumps against what the same
decoders give on the PC (img-host-test's scale mode: the decoder's own reduction, its own shrink), at the places the
viewer said (-v).
usage: zview-check.py OUT LOG1 LOG2 IMGHOST [LOG3]"""
import os
import re
import subprocess
import sys

import numpy as np

OUT, L1, L2, HOST = sys.argv[1:5]
L3 = sys.argv[5] if len(sys.argv) > 5 else None
fails = 0


def check(name, ok):
    global fails
    print(("PASS " if ok else "FAIL ") + name)
    if not ok:
        fails += 1


def dump(name, W=640, H=480):
    p = os.path.join(OUT, name + ".raw")
    if not os.path.exists(p) or os.path.getsize(p) != W * H * 4:
        return None
    return np.frombuffer(open(p, "rb").read(), np.uint8).reshape(H, W, 4)[..., 1:4]


def host(path, dw, dh, x0, y0, cw, ch, shrink):
    o = os.path.join(OUT, "exp.raw")
    r = subprocess.run([HOST, "scale", path, str(dw), str(dh), str(x0), str(y0), str(cw), str(ch), o, str(shrink)],
                       capture_output=True)
    if r.returncode:
        return None
    data = open(o, "rb").read()
    nl = data.index(b"\n")
    w, h = map(int, data[:nl].split())
    return np.frombuffer(data[nl + 1:], np.uint8).reshape(h, w, 4)[..., 1:4]     # (A R G B: opaque ones only)


# the log's events in order, with the state at each dump
HEAD = re.compile(r"zenith-view: (\S+) (\S+) (\d+)x(\d+) \((\d+)x(\d+) square\), (.*), decoded at (\d+)x(\d+) \(shrink (\d)\)")
SHOWN = re.compile(r"zenith-view: shown at (-?\d+),(-?\d+) (\d+)x(\d+) of a (\d+)x(\d+) base \(screen\), rotated (\d+), "
                   r"area (\d+),(\d+) (\d+)x(\d+)")
DETAIL = re.compile(r"zenith-view: detail (\d+),(\d+) (\d+)x(\d+) of (\d+)x(\d+): (\d+) tiles, shown at (-?\d+),(-?\d+) "
                    r"(\d+)x(\d+) \(screen\)")
DUMP = re.compile(r"ztgallery: dump /root/zv/(\w+)\.raw")


def states(log):
    st, head, shown, detail = {}, None, None, None
    for ln in open(log, errors="replace"):
        m = HEAD.search(ln)
        if m:
            head, detail = m.groups(), None
            continue
        m = SHOWN.search(ln)
        if m:
            shown = tuple(int(v) for v in m.groups())
            continue
        m = DETAIL.search(ln)
        if m:
            detail = tuple(int(v) for v in m.groups())
            continue
        m = DUMP.search(ln)
        if m:
            st[m.group(1)] = (head, shown, detail)
    return st


S = states(L1)
data = os.path.join(OUT, "data")


def region(img, x, y, w, h):
    return img[y:y + h, x:x + w]


def exact(dname, title, rot=0):
    """the base shown pixel for pixel: the dump at the shown place against the host's decode (turned)"""
    if dname not in S or not S[dname][0] or not S[dname][1]:
        check("%s: %s (no state before the dump)" % (dname, title), False)
        return
    head, shown, _ = S[dname]
    d = dump(dname)
    x, y, w, h, bw, bh, r = shown[:7]
    e = host(os.path.join(data, head[0]), bw, bh, 0, 0, bw, bh, int(head[9]))
    if d is None or e is None:
        check("%s: %s (no dump or no host decode)" % (dname, title), False)
        return
    e = np.rot90(e, k=-(r // 90))
    if (w, h) != (e.shape[1], e.shape[0]):
        check("%s: %s (shown %dx%d, the base turned %dx%d: not pixel for pixel)" % (dname, title, w, h, e.shape[1],
                                                                                      e.shape[0]), False)
        return
    got = region(d, x, y, w, h)
    bad = int((got != e).any(axis=2).sum())
    check("%s: %s: %dx%d at %d,%d, every pixel the decoder's (%d differ)" % (dname, title, w, h, x, y, bad), bad == 0)


exact("d1", "a 240 x 160 PNG smaller than the window, shown at 100 %, centred")
exact("d1b", "the same after the info panel was opened and closed (the window drawn again)")
if "d1" in S and S["d1"][1]:
    x, y, w, h, bw, bh, r, ax, ay, aw, ah = S["d1"][1]
    check("d1: centred in the picture area", abs((x - ax) - (aw - w) // 2) <= 1 and abs((y - ay) - (ah - h) // 2) <= 1)
exact("d2", "the 1600 x 1200 JPEG fitted (decoded at 1/2, reduced by the decoder to the shown size)")
if "d2" in S and S["d2"][0]:
    check("d2: the JPEG decoded at 1/2 or smaller (scaled decode)", int(S["d2"][0][9]) >= 1)
exact("d4", "turned a quarter right and fitted: the sharper decode afterwards, turned while its tiles were made")
for dn, nm in (("d6", "3-prog.jpg"), ("d7", "4-ham.iff"), ("d8", "7-alpha.png")):
    check("%s: %s opened by next (%s)" % (dn, nm, S.get(dn, (None,))[0] and S[dn][0][1]),
          dn in S and S[dn][0] is not None and S[dn][0][0] == nm)
exact("d6", "a progressive JPEG fitted")
exact("d7", "an IFF HAM6 picture (lores: square pixels)")
log = open(L1, errors="replace").read()
for nm, fmt in (("5-pal.bmp", "BMP"), ("6-dots.gif", "GIF"), ("7-alpha.png", "PNG"), ("4-ham.iff", "ILBM")):
    check("%s decoded by /lib/img/%s" % (nm, fmt.lower()), re.search(r"zenith-view: %s %s .*\n(.*\n)*?.*zenith-view: %s "
                                                                      r"decoded" % (re.escape(nm), fmt, re.escape(nm)),
                                                                      log) is not None)
check("back with BS five times: the photo again, Heritage and Undercity shown (screenshots)",
      log.count("ztgallery: await themed") >= 2 and dump("d9") is not None and dump("d10") is not None)
m = re.search(r"zenith-view: window \d+ at \d+,\d+ inside (\d+)x(\d+), picture area (\d+)x(\d+), shown in (\d+) ms", log)
check("the window opened and the first picture shown (%s ms, an emulator's figure)" % (m.group(5) if m else "?"),
      m is not None)
mem = [int(v) for v in re.findall(r"decoded in \d+ ms, \d+ tiles, (\d+) KB in the server", log)]
check("every picture's tiles within the server's room for one client (%s KB at most)" % (max(mem) if mem else "?"),
      bool(mem) and max(mem) <= 4096)
# 640 x 256
S2 = states(L2)
# e3: 100 %: the detail of the part on view (this run's machine has the room for it)
if "e3" in S2 and S2["e3"][2] and S2["e3"][1]:
    head, shown, det = S2["e3"]
    x0, y0, w, h, dw, dh, nt, sx, sy, sw, sh = det
    ax, ay, aw, ah = shown[7:11]
    d = dump("e3", 640, 256)
    e = host(os.path.join(data, head[0]), dw, dh, x0, y0, w, h, 0)
    ok = d is not None and e is not None and (sw, sh) == (w, h) and dw == 1600
    if ok:
        X0, Y0, X1, Y1 = max(sx, ax), max(sy, ay), min(sx + sw, ax + aw), min(sy + sh, ay + ah)
        got = d[Y0:Y1, X0:X1]
        exp = e[Y0 - sy:Y1 - sy, X0 - sx:X1 - sx]
        bad = int((got != exp).any(axis=2).sum())
        check("e3: 100 %%: the part on view decoded at full size (%dx%d at %d,%d of 1600x1200, %d tiles), %dx%d on view "
              "exact (%d differ)" % (w, h, x0, y0, nt, X1 - X0, Y1 - Y0, bad), bad == 0 and X1 > X0 and Y1 > Y0)
    else:
        check("e3: 100 %%: the detail (%s)" % (det,), False)
else:
    check("e3: 100 %: a detail decoded for the part on view", False)
l2 = open(L2, errors="replace").read()
m = SHOWN.search(l2)
ok = m is not None and dump("e1", 640, 256) is not None
if ok:
    x, y, w, h, bw, bh, r, ax, ay, aw, ah = (int(v) for v in m.groups())
    ok = x >= ax and y >= ay and x + w <= ax + aw and y + h <= ay + ah and ay + ah <= 256 and ax + aw <= 640
check("640 x 256: the photo fitted inside the picture area, the area inside the screen; the info panel (screenshots)",
      ok and dump("e2", 640, 256) is not None)


def area(img, dw, dh):
    """(D73) the exact area average of an RGB picture made dw x dh: each new pixel the mean of what it covers"""
    def weights(s, d):
        m = np.zeros((d, s))
        for o in range(d):
            a, b = o * s / d, (o + 1) * s / d
            for x in range(int(a), min(s, int(np.ceil(b)))):
                m[o, x] = max(0.0, min(b, x + 1) - max(a, x))
            m[o] /= m[o].sum()
        return m
    wy, wx = weights(img.shape[0], dh), weights(img.shape[1], dw)
    return np.stack([wy @ img[..., c].astype(np.float64) @ wx.T for c in range(3)], axis=2)


if L3:
    from PIL import Image
    S3 = states(L3)
    l3 = open(L3, errors="replace").read()
    # f1: text fitted: the decoder's pixels exactly, and close to the exact area average (a good viewer's reduction)
    if "f1" in S3 and S3["f1"][1]:
        x, y, w, h, bw, bh, r, ax, ay, aw, ah = S3["f1"][1]
        d = dump("f1", 640, 256)
        src = np.asarray(Image.open(os.path.join(data, "t", "8-text.png")).convert("RGB"))
        ok = d is not None and (w, h) == (bw, bh) and w < src.shape[1]
        psnr = 0.0
        if ok:
            ref = area(src, w, h)
            mse = ((d[y:y + h, x:x + w].astype(np.float64) - ref) ** 2).mean()
            psnr = 99.0 if mse == 0 else 10 * np.log10(255.0 ** 2 / mse)
        check("f1: 560 x 400 text fitted to %dx%d (decoded at the shown size, not stretched): PSNR %.1f dB against the "
              "exact area average (at least 40)" % (w, h, psnr), ok and psnr >= 40)
    else:
        check("f1: the text picture fitted (no state before the dump)", False)
    # f2: a PNG of the screen's size: at 100 % from its top left, every pixel on view its own
    check("f2: a screenshot of this screen (640 x 256 PNG) opened at 100 %", "a screenshot of this screen: at 100 %" in l3)
    if "f2" in S3 and S3["f2"][1]:
        x, y, w, h, bw, bh, r, ax, ay, aw, ah = S3["f2"][1]
        d = dump("f2", 640, 256)
        src = np.asarray(Image.open(os.path.join(data, "t", "9-screen.png")).convert("RGB"))
        ok = d is not None and (x, y) == (ax, ay) and (w, h) == (640, 256)
        bad = -1
        if ok:
            got, exp = d[ay:ay + ah, ax:ax + aw], src[:ah, :aw]
            bad = int((got != exp).any(axis=2).sum())
        check("f2: at its top left (%d,%d), %dx%d shown; the %dx%d on view pixel for pixel (%d differ)" %
              (x, y, w, h, aw, ah, bad), ok and bad == 0)
    else:
        check("f2: the screenshot shown (no state before the dump)", False)
print("zview-check: %s" % ("ok" if not fails else "%d failed" % fails))
sys.exit(1 if fails else 0)
