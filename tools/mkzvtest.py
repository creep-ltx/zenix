#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Pictures for zenith-view's tests (DESIGN D70 stage 10, docs/d70-zenith.md 26), made here from numbers: nobody else's
pictures. scene() is also tools/img-host-test.py's test picture.

  mkzvtest.py DIR     1-small.png (240 x 160, opaque: shown pixel for pixel), 2-photo.jpg (a rendered landscape,
                      1600 x 1200, larger than the server's room for one picture at 100 %: the detail), 3-prog.jpg
                      (progressive, 640 x 480), 4-ham.iff (HAM6, lores) and 6-dots.gif from tools/mkpics.py, 5-pal.bmp
                      (8-bit palette), 7-alpha.png (see-through edges); D73: t/8-text.png (560 x 400 of small text
                      and thin lines: fitted at 3/4, the area average) and t/9-screen.png (640 x 256: a screenshot of
                      the test's third screen, opened at 100 %)"""
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image


def scene(w, h, seed=1):
    """an outdoor scene drawn from numbers: RGB uint8 h x w x 3"""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:h, 0:w].astype(np.float64)
    img = np.zeros((h, w, 3))
    t = y / max(h - 1, 1)
    img[..., 0] = 40 + 120 * t
    img[..., 1] = 90 + 100 * t
    img[..., 2] = 200 - 60 * t
    cx, cy, r = w * 0.7, h * 0.3, min(w, h) * 0.12
    d = np.hypot(x - cx, y - cy)
    sun = np.clip((r - d) / 2.0, 0, 1)[..., None]
    img = img * (1 - sun) + np.array([255, 220, 120]) * sun
    hill = h * 0.6 + np.sin(x / max(w, 1) * 6.0) * h * 0.08
    g = (y > hill)[..., None]
    img = np.where(g, np.array([40, 120, 50]) + 30 * np.sin(x / 7.0)[..., None], img)
    floor = y > h * 0.8
    chk = ((x // 8 + y // 8) % 2 == 0)
    img[floor & chk] = [230, 230, 230]
    img[floor & ~chk] = [30, 30, 60]
    img[(x.astype(int) % 23 == 0) & (y < h * 0.5)] = [255, 255, 255]     # fine lines
    img += rng.normal(0, 4, img.shape)                                     # grain
    return np.clip(img + 0.5, 0, 255).astype(np.uint8)


def landscape(w, h, seed=7):
    """a dusk over mountains and a lake: a sky gradient, a low sun and its glow, three ridges fading into the haze,
    their reflection in the water broken by ripples, a few stars, film grain. RGB uint8 h x w x 3"""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:h, 0:w].astype(np.float64)
    u, v = x / w, y / h
    horizon = 0.62
    t = np.clip(v / horizon, 0, 1)[..., None]
    top, mid, low = np.array([18, 24, 62.]), np.array([112, 70, 120.]), np.array([250, 150, 90.])
    sky = np.where(t < 0.6, top + (mid - top) * (t / 0.6), mid + (low - mid) * ((t - 0.6) / 0.4))
    sx, sy, sr = 0.63, 0.40, 0.035
    d = np.hypot((u - sx) * w / h, v - sy)
    glow = np.exp(-d * 7.0)[..., None]
    sky = sky + np.array([255, 170, 90.]) * glow * 0.55
    sun = np.clip((sr - d) * h / 2.0, 0, 1)[..., None]
    sky = sky * (1 - sun) + np.array([255, 236, 190.]) * sun
    stars = (rng.random((h, w)) > 0.9985) & (v < 0.35)
    sky[stars] = sky[stars] + (255 - sky[stars]) * 0.8
    img = sky.copy()

    def ridge(base, amp, freq, phase, rough):
        xs = np.linspace(0, 1, w)
        r = base + amp * (np.sin(xs * freq + phase) * 0.6 + np.sin(xs * freq * 2.3 + phase * 1.7) * 0.3 +
                          np.sin(xs * freq * 5.1 + phase * 0.3) * 0.1)
        n = np.convolve(rng.normal(0, rough, w + 32), np.ones(9) / 9, "same")[16:16 + w]
        return r + n * 0.012, r

    for base, amp, freq, phase, col, haze in ((0.45, 0.07, 5.0, 0.4, (70, 52, 92), 0.55),
                                                (0.51, 0.06, 8.0, 2.1, (44, 34, 66), 0.35),
                                                (0.57, 0.05, 13.0, 4.0, (24, 20, 40), 0.15)):
        r, r0 = ridge(base, amp, freq, phase, 1.0)
        m = (v > r[None, :]) & (v < horizon)
        c = np.array(col, float) * (1 - haze) + np.array([200, 120, 110.]) * haze
        shade = (1 - np.clip((v - r0[None, :] + 0.02) * 3, 0, 0.45))[..., None]   # (by the smooth ridge: no stripes)
        img = np.where(m[..., None], c * shade, img)
    water = v >= horizon
    my = np.clip(2 * horizon - v, 0, horizon - 1e-6)
    ripple = (np.sin(y * 0.9 + np.sin(x * 0.03) * 3) * (1.5 + 12 * (v - horizon))).astype(int)
    yy = np.clip((my * h).astype(int), 0, h - 1)
    xx = np.clip(x.astype(int) + ripple, 0, w - 1)
    refl = img[yy, xx] * 0.72 + np.array([10, 12, 30.]) * 0.28
    img = np.where(water[..., None], refl, img)
    img += rng.normal(0, 2.2, img.shape)
    return np.clip(img + 0.5, 0, 255).astype(np.uint8)


def main(d):
    os.makedirs(d, exist_ok=True)
    Image.fromarray(scene(240, 160, 11)).save(os.path.join(d, "1-small.png"))
    Image.fromarray(landscape(1600, 1200)).save(os.path.join(d, "2-photo.jpg"), quality=88, subsampling=2)
    Image.fromarray(landscape(640, 480, 9)).save(os.path.join(d, "3-prog.jpg"), quality=85, progressive=True)
    t = os.path.join(d, "pics")
    subprocess.run([sys.executable, os.path.join(os.path.dirname(__file__), "mkpics.py"), "pics", t], check=True,
                   capture_output=True)
    shutil.copyfile(os.path.join(t, "ham.iff"), os.path.join(d, "4-ham.iff"))
    shutil.copyfile(os.path.join(t, "dots.gif"), os.path.join(d, "6-dots.gif"))
    shutil.rmtree(t)
    Image.fromarray(landscape(320, 200, 3)).quantize(256).save(os.path.join(d, "5-pal.bmp"))
    a = landscape(200, 200, 5)
    yy, xx = np.mgrid[0:200, 0:200]
    al = np.clip(255 - np.hypot(xx - 100, yy - 100) * 2.6, 0, 255).astype(np.uint8)
    Image.fromarray(np.dstack([a, al])).save(os.path.join(d, "7-alpha.png"))
    os.makedirs(os.path.join(d, "t"), exist_ok=True)
    for name, (w, h) in (("8-text.png", (560, 400)), ("9-screen.png", (640, 256))):
        Image.fromarray(text_picture(w, h)).save(os.path.join(d, "t", name))


def text_picture(w, h):
    """(D73) a screenshot-like picture: rows of small text and thin lines on a light ground, RGB uint8"""
    from PIL import ImageDraw
    im = Image.new("RGB", (w, h), (244, 245, 247))
    dr = ImageDraw.Draw(im)
    dr.rectangle([0, 0, w - 1, 22], fill=(233, 236, 240))
    for k in range((h - 30) // 19):
        y = 28 + k * 19
        dr.text((10, y), "package%02d   0.2   installed   %d KB" % (k, 13 * k + 7), fill=(30, 35, 41))
        dr.line([(0, y + 16), (w - 1, y + 16)], fill=(201, 206, 214))
    for x in range(w // 2, w, 9):
        dr.line([(x, 30), (x, h - 1)], fill=(90, 100, 110))
    return np.asarray(im)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.stderr.write(__doc__)
        sys.exit(2)
    main(sys.argv[1])
