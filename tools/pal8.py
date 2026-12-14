#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Zenith's 8-bit palette of a theme and its dither (docs/d70-zenith.md 24.3), as a model: written from the rule's
words, not from deep.c. tools/mkthemes.py builds a theme's ramps with it and measures them; tools/ztmodel.py and
tools/zsmodel.py check the server's 8-bit pushes against it.

The card's palette with a theme's ramps (DPY_WM_PAL8): 0-15 the 16 classic pens, 16 .. 16 + n - 1 the ramps' n
entries (at most 112), 128-252 a 5 x 5 x 5 cube (levels 0, 64, 128, 191, 255), the rest black. A colour's index at
the 4 x 4 matrix's threshold t (0..15):

  1. a pen's exact colour: the lowest such pen;
  2. e = the nearest entry (squared distance, the lowest index on a tie); at distance 0: e;
  3. its neighbour on its ramp: e - 1 and e + 1 when they are on e's ramp (an entry flagged "start" begins a ramp),
     the nearer one (e - 1 on a tie); none: e when its distance is at most limit^2, else 6;
  4. A = e, B = the neighbour, D = B - A, L = |D|^2, dot = (c - A) . D; dot <= 0: e when |c - A|^2 <= limit^2, else
     6; else dc = min(dot, L), f = (16 dc + L // 2) // L, Q = A + (D f + 8) // 16 a gun (floor), and when |c - Q|^2
     <= limit^2: B when 32 dc > (2t + 1) L, else A; else 6;
  5. (no ramps: stage 7's palette and rule, tools/ztmodel.py's dither8)
  6. the cube: each gun its lower or upper level, the upper when (v - lo) * 32 > (2t + 1) * (hi - lo)."""
import numpy as np

BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.int64)
PAL8MAX = 112
CUBE0 = 128
LV5 = [(k * 255 + 2) // 4 for k in range(5)]          # 0, 64, 128, 191, 255
START = 0x01000000


def palette(pens, ent):
    """the card's 256 colours (0x00RRGGBB) for these pens and ramps' entries (flags masked)"""
    p = [0] * 256
    for i in range(16):
        p[i] = pens[i] & 0xFFFFFF
    for i, e in enumerate(ent):
        p[16 + i] = e & 0xFFFFFF
    for i in range(125):
        p[CUBE0 + i] = LV5[i // 25] << 16 | LV5[i // 5 % 5] << 8 | LV5[i % 5]
    return p


def _cube(v, t):
    lv = np.array(LV5, np.int64)
    k = np.clip(np.searchsorted(lv, v, side='right') - 1, 0, 3)
    lo, hi = lv[k], lv[k + 1]
    return k + ((v - lo) * 32 > (2 * t + 1) * (hi - lo))


def table(cols, pens, ent, limit):
    """each colour's 16 indices (threshold t = 0..15): an array len(cols) x 16"""
    cols = np.asarray(cols, np.int64) & 0xFFFFFF
    t = np.arange(16, dtype=np.int64)[None, :]
    c = np.stack([cols >> 16 & 255, cols >> 8 & 255, cols & 255], axis=1)          # N x 3
    cube = (CUBE0 + _cube(c[:, 0:1], t) * 25 + _cube(c[:, 1:2], t) * 5 + _cube(c[:, 2:3], t))
    out = cube.copy()
    n = len(ent)
    if n:
        E = np.array([[e >> 16 & 255, e >> 8 & 255, e & 255] for e in ent], np.int64)
        st = np.array([bool(e & START) or i == 0 for i, e in enumerate(ent)])
        d = ((c[:, None, :] - E[None, :, :]) ** 2).sum(axis=2)                        # N x n
        e = d.argmin(axis=1)                                                           # (the first on a tie)
        de = d[np.arange(len(c)), e]
        lim2 = limit * limit
        hasp = (e > 0) & ~st[e]
        hasq = (e + 1 < n) & ~st[np.minimum(e + 1, n - 1)]
        dp = np.where(hasp, d[np.arange(len(c)), np.maximum(e - 1, 0)], 1 << 40)
        dq = np.where(hasq, d[np.arange(len(c)), np.minimum(e + 1, n - 1)], 1 << 40)
        nb = np.where(~hasp & ~hasq, -1, np.where(dp <= dq, e - 1, e + 1))
        A = E[e]
        B = E[np.maximum(nb, 0)]
        D = B - A
        L = (D * D).sum(axis=1)
        dot = ((c - A) * D).sum(axis=1)
        alone = (nb < 0) | (dot <= 0) | (L == 0)
        Ls = np.maximum(L, 1)
        dc = np.minimum(np.maximum(dot, 0), L)
        f = (16 * dc + Ls // 2) // Ls
        Q = A + (D * f[:, None] + 8) // 16
        r2 = ((c - Q) ** 2).sum(axis=1)
        okalone = alone & (de <= lim2)
        okseg = ~alone & (r2 <= lim2)
        up = 32 * dc[:, None] > (2 * t + 1) * Ls[:, None]
        seg = np.where(up, 16 + np.maximum(nb, 0)[:, None], 16 + e[:, None])
        out = np.where(okalone[:, None], 16 + e[:, None], out)
        out = np.where(okseg[:, None], seg, out)
        out = np.where((de == 0)[:, None], 16 + e[:, None], out)
    for i in range(15, -1, -1):
        out = np.where((cols == (pens[i] & 0xFFFFFF))[:, None], i, out)
    return out


def dither(rgb, pens, ent, limit, x0=0, y0=0):
    """a picture of 0x00RRGGBB (H x W, int64) -> its palette indices (the matrix at the card's (x0, y0) onwards)"""
    H, W = rgb.shape
    u, inv = np.unique(rgb & 0xFFFFFF, return_inverse=True)
    tab = table(u, pens, ent, limit)
    t = BAYER[(np.arange(H)[:, None] + y0) & 3, (np.arange(W)[None, :] + x0) & 3]
    return tab[inv.reshape(H, W), t]


def ramp(stops, n):
    """n entries along a polyline of colours (0x00RRGGBB), evenly by length, both ends included"""
    P = np.array([[s >> 16 & 255, s >> 8 & 255, s & 255] for s in stops], float)
    seg = np.sqrt(((P[1:] - P[:-1]) ** 2).sum(axis=1))
    cum = np.concatenate([[0], np.cumsum(seg)])
    out = []
    for k in range(n):
        x = cum[-1] * k / (n - 1) if n > 1 else 0
        i = min(np.searchsorted(cum, x, side='right') - 1, len(seg) - 1)
        u = (x - cum[i]) / seg[i] if seg[i] else 0
        v = P[i] + (P[i + 1] - P[i]) * u
        out.append(int(round(v[0])) << 16 | int(round(v[1])) << 8 | int(round(v[2])))
    dedup = []
    for v in out:
        if not dedup or dedup[-1] != v:
            dedup.append(v)
    return dedup
