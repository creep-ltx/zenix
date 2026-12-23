// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: the picture sent to the Amiga (docs/d119-remote-render.md section 6). What the client shows is kept
// here as the source colours last sent (`sent`); each new capture is compared with it in 16 x 16 tiles, the changed
// tiles joined into rectangles, and each rectangle sent as one colour (S_FILL) or as bytes with a palette (mode 0)
// or as the screen's pens (mode 1), in PackBits runs when they pay. A scroll is first a S_COPY of what the client
// already has.
package main

import (
	"sort"
)

type picture struct {
	w, h int
	px   []uint32 // 0x00RRGGBB, rows w apart
}

func newPicture(w, h int) *picture { return &picture{w: w, h: h, px: make([]uint32, w*h)} }

type rect struct{ x, y, w, h int }

const tile = 16

// encoder holds one client's picture state and choices.
type encoder struct {
	mode     int      // 0 a palette per rectangle, 1 the client's pens
	pens     []uint32 // mode 1
	maxCol   int      // colours a rectangle at most (mode 0), 2-256
	dither   bool
	maxmsg   int
	sent     *picture // nil: the client has nothing (everything is sent)
	shown    *picture // what the client shows after the messages so far (the palette's colours): the tests' truth
	penCache []int16  // mode 1: 15-bit colour -> nearest pen (-1 not yet)
	stats    encStats
	codings  int // 1 runs, 2 LZ4 (the client's C_HELLO flags)
	scale    int // (D124) the picture is 1/scale of the view's pixels: the messages' places and sizes times scale
}

type encStats struct {
	frames, rects, fills, copies, pixels, bytes int
}

func newEncoder(mode int, pens []uint32, maxCol int, dither bool, maxmsg int) *encoder {
	if maxCol < 2 || maxCol > 256 {
		maxCol = 256
	}
	e := &encoder{mode: mode, pens: pens, maxCol: maxCol, dither: dither, maxmsg: maxmsg, codings: 3, scale: 1}
	if mode == 1 {
		e.penCache = make([]int16, 32768)
		for i := range e.penCache {
			e.penCache[i] = -1
		}
	}
	return e
}

// reset forgets what the client has (a new size, a lost connection's picture): the next frame is whole.
func (e *encoder) reset() { e.sent = nil }

// refresh marks a part as lost on the client (it is sent again whatever it holds): its pixels in the model are made
// no colour, so the next frame's diff finds them changed (a forced tile alone would be tightened away)
func (e *encoder) refresh(r rect) {
	if e.sent == nil {
		return
	}
	x0, y0 := max(r.x, 0), max(r.y, 0)
	x1, y1 := min(r.x+r.w, e.sent.w), min(r.y+r.h, e.sent.h)
	for y := y0; y < y1; y++ {
		for x := x0; x < x1; x++ {
			e.sent.px[y*e.sent.w+x] = 0xFF000000
		}
	}
}

// frame compares n with what the client has and returns the messages (between S_FRAME and S_END) that make the
// client show n. dy is how far the page scrolled down since the last frame (pixels of the view; 0 none).
func (e *encoder) frame(n *picture, dx, dy int) [][]byte {
	var out [][]byte
	if e.sent == nil || e.sent.w != n.w || e.sent.h != n.h {
		e.sent = newPicture(n.w, n.h)
		e.shown = newPicture(n.w, n.h)
		for i := range e.sent.px {
			e.sent.px[i] = 0xFF000000 // never a colour: everything differs
		}
	} else if dx == 0 && dy != 0 && abs(dy) < n.h && e.copyPays(n, dy) {
		out = append(out, e.copy(dy))
		e.stats.copies++
	}
	dirty := e.dirtyTiles(n)
	for _, r := range joinTiles(dirty, n) {
		r = e.tighten(n, r)
		if r.w <= 0 {
			continue
		}
		out = append(out, e.encodeRect(n, r)...)
	}
	e.stats.frames++
	return out
}

func abs(v int) int {
	if v < 0 {
		return -v
	}
	return v
}

// copyPays: after the scroll, would at least half of the overlap (sampled) already be right?
func (e *encoder) copyPays(n *picture, dy int) bool {
	w, h := n.w, n.h
	same, all := 0, 0
	for y := 0; y < h-abs(dy); y += 4 {
		sy, ny := y+dy, y // dy > 0: the client's row y+dy becomes row y
		if dy < 0 {
			sy, ny = y, y-dy
		}
		so, no := sy*w, ny*w
		for x := 0; x < w; x += 7 {
			all++
			if e.sent.px[so+x] == n.px[no+x] {
				same++
			}
		}
	}
	return all > 0 && same*2 >= all
}

// copy moves the client's picture by dy (and sent with it) -> the S_COPY message.
func (e *encoder) copy(dy int) []byte {
	w, h := e.sent.w, e.sent.h
	m := newMsg(S_COPY)
	if dy > 0 {
		copy(e.sent.px, e.sent.px[dy*w:])
		copy(e.shown.px, e.shown.px[dy*w:])
		m.s16(0)
		m.s16(dy * e.scale)
		m.u16(w * e.scale)
		m.u16((h - dy) * e.scale)
		m.s16(0)
		m.s16(0)
		for i := (h - dy) * w; i < h*w; i++ {
			e.sent.px[i] = 0xFF000000
		}
	} else {
		d := -dy
		copy(e.sent.px[d*w:], e.sent.px[:(h-d)*w])
		copy(e.shown.px[d*w:], e.shown.px[:(h-d)*w])
		m.s16(0)
		m.s16(0)
		m.u16(w * e.scale)
		m.u16((h - d) * e.scale)
		m.s16(0)
		m.s16(d * e.scale)
		for i := 0; i < d*w; i++ {
			e.sent.px[i] = 0xFF000000
		}
	}
	return m.done()
}

func (e *encoder) dirtyTiles(n *picture) []bool {
	tw, th := (n.w+tile-1)/tile, (n.h+tile-1)/tile
	d := make([]bool, tw*th)
	for ty := 0; ty < th; ty++ {
		y1 := min((ty+1)*tile, n.h)
		for tx := 0; tx < tw; tx++ {
			x0, x1 := tx*tile, min((tx+1)*tile, n.w)
		rows:
			for y := ty * tile; y < y1; y++ {
				o := y * n.w
				a, b := e.sent.px[o+x0:o+x1], n.px[o+x0:o+x1]
				for i := range a {
					if a[i] != b[i] {
						d[ty*tw+tx] = true
						break rows
					}
				}
			}
		}
	}
	return d
}

// joinTiles: runs of changed tiles in each tile row, joined with the run of the same extent in the row above.
func joinTiles(d []bool, n *picture) []rect {
	tw, th := (n.w+tile-1)/tile, (n.h+tile-1)/tile
	var out []rect
	open := map[[2]int]int{} // (x0, x1) -> index in out of the rectangle ending on the row above
	for ty := 0; ty < th; ty++ {
		next := map[[2]int]int{}
		for tx := 0; tx < tw; {
			if !d[ty*tw+tx] {
				tx++
				continue
			}
			s := tx
			for tx < tw && d[ty*tw+tx] {
				tx++
			}
			k := [2]int{s, tx}
			x0, x1 := s*tile, min(tx*tile, n.w)
			y0, y1 := ty*tile, min((ty+1)*tile, n.h)
			if i, ok := open[k]; ok {
				out[i].h = y1 - out[i].y
				next[k] = i
			} else {
				out = append(out, rect{x0, y0, x1 - x0, y1 - y0})
				next[k] = len(out) - 1
			}
		}
		open = next
	}
	return out
}

// tighten shrinks r to the pixels that differ (or keeps it whole when the part was lost on the client).
func (e *encoder) tighten(n *picture, r rect) rect {
	x0, y0, x1, y1 := r.x+r.w, r.y+r.h, r.x-1, r.y-1
	for y := r.y; y < r.y+r.h; y++ {
		o := y * n.w
		for x := r.x; x < r.x+r.w; x++ {
			if e.sent.px[o+x] != n.px[o+x] {
				if x < x0 {
					x0 = x
				}
				if x > x1 {
					x1 = x
				}
				if y < y0 {
					y0 = y
				}
				y1 = y
			}
		}
	}
	if x1 < x0 {
		return rect{}
	}
	return rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1}
}

// encodeRect sends r of n in bands that fit the client's message and decode buffer.
func (e *encoder) encodeRect(n *picture, r rect) [][]byte {
	budget := (e.maxmsg - 32 - 768) * 127 / 128
	rows := max(1, min(r.h, min(65536/r.w, budget/r.w)))
	var out [][]byte
	for y := r.y; y < r.y+r.h; y += rows {
		b := rect{r.x, y, r.w, min(rows, r.y+r.h-y)}
		out = append(out, e.encodeBand(n, b))
		for yy := b.y; yy < b.y+b.h; yy++ {
			o := yy*n.w + b.x
			copy(e.sent.px[o:o+b.w], n.px[o:o+b.w])
		}
	}
	return out
}

func (e *encoder) encodeBand(n *picture, r rect) []byte {
	hist := map[uint32]int{}
	for y := r.y; y < r.y+r.h; y++ {
		o := y*n.w + r.x
		for _, c := range n.px[o : o+r.w] {
			hist[c]++
		}
	}
	e.stats.pixels += r.w * r.h
	if len(hist) == 1 {
		var c uint32
		for k := range hist {
			c = k
		}
		fc := c
		if e.mode == 1 {
			fc = e.pens[e.nearestPen(c)]
		}
		e.paint(r, func(int) uint32 { return fc })
		m := newMsg(S_FILL)
		m.s16(r.x * e.scale)
		m.s16(r.y * e.scale)
		m.u16(r.w * e.scale)
		m.u16(r.h * e.scale)
		if e.mode == 1 {
			m.u8(e.nearestPen(c))
			m.u8(0)
			m.u8(0)
		} else {
			m.u8(int(c >> 16 & 255))
			m.u8(int(c >> 8 & 255))
			m.u8(int(c & 255))
		}
		m.u8(0)
		e.stats.fills++
		b := m.done()
		e.stats.bytes += len(b)
		return b
	}
	idx := make([]byte, r.w*r.h)
	var pal []uint32
	if e.mode == 1 {
		dith := e.dither && len(hist) > 64
		for y := 0; y < r.h; y++ {
			o := (r.y+y)*n.w + r.x
			for x := 0; x < r.w; x++ {
				c := n.px[o+x]
				if dith {
					c = bayerShift(c, r.x+x, r.y+y, 48)
				}
				idx[y*r.w+x] = byte(e.nearestPen(c))
			}
		}
	} else if len(hist) <= e.maxCol {
		pal = make([]uint32, 0, len(hist))
		for c := range hist {
			pal = append(pal, c)
		}
		sort.Slice(pal, func(i, j int) bool { return pal[i] < pal[j] })
		at := make(map[uint32]byte, len(pal))
		for i, c := range pal {
			at[c] = byte(i)
		}
		for y := 0; y < r.h; y++ {
			o := (r.y+y)*n.w + r.x
			for x := 0; x < r.w; x++ {
				idx[y*r.w+x] = at[n.px[o+x]]
			}
		}
	} else {
		// (D124) the most frequent colours exactly (a page's background, its text: a flat area must never come out a
		// shade off, nor dithered), the rest of the palette by median cut over the others (a photo's)
		pal = exactColours(hist, e.maxCol/4)
		exact := make(map[uint32]byte, len(pal))
		for i, c := range pal {
			exact[c] = byte(i)
		}
		rest := make(map[uint32]int, len(hist))
		for c, k := range hist {
			if _, ok := exact[c]; !ok {
				rest[c] = k
			}
		}
		pal = append(pal, medianCut(rest, e.maxCol-len(pal))...)
		near := make([]int16, 32768)
		for i := range near {
			near[i] = -1
		}
		amp := 0
		if e.dither {
			amp = 12
		}
		for y := 0; y < r.h; y++ {
			o := (r.y+y)*n.w + r.x
			for x := 0; x < r.w; x++ {
				c := n.px[o+x]
				if i, ok := exact[c]; ok {
					idx[y*r.w+x] = i
					continue
				}
				if amp > 0 {
					c = bayerShift(c, r.x+x, r.y+y, amp)
				}
				k := c>>9&0x7C00 | c>>6&0x3E0 | c>>3&0x1F
				if near[k] < 0 {
					near[k] = int16(nearest(pal, c))
				}
				idx[y*r.w+x] = byte(near[k])
			}
		}
	}
	e.paint(r, func(i int) uint32 {
		if e.mode == 1 {
			return e.pens[idx[i]]
		}
		return pal[idx[i]]
	})
	coded, coding := idx, 0
	if e.codings&2 != 0 {
		if l := lz4Block(idx); len(l) < len(coded) {
			coded, coding = l, 2
		}
	}
	if e.codings&1 != 0 {
		if pb := packBits(idx); len(pb) < len(coded) {
			coded, coding = pb, 1
		}
	}
	m := newMsg(S_PIXELS)
	m.s16(r.x * e.scale)
	m.s16(r.y * e.scale)
	m.u16(r.w * e.scale)
	m.u16(r.h * e.scale)
	m.u8(coding)
	if e.scale > 1 { // (D124: only a client that said CF_D124 gets a scale)
		m.u8(e.scale)
	} else {
		m.u8(0)
	}
	m.u16(len(pal))
	for _, c := range pal {
		m.u8(int(c >> 16 & 255))
		m.u8(int(c >> 8 & 255))
		m.u8(int(c & 255))
	}
	m.u32(uint32(len(coded)))
	m.bytes(coded)
	e.stats.rects++
	b := m.done()
	e.stats.bytes += len(b)
	return b
}

var bayer4 = [16]int{0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}

// bayerShift moves c by the ordered dither's threshold at x, y (amp: the step between levels, about)
func bayerShift(c uint32, x, y, amp int) uint32 {
	t := (bayer4[(y&3)*4+(x&3)]*2 - 15) * amp / 32
	ch := func(v uint32) uint32 {
		n := int(v) + t
		if n < 0 {
			n = 0
		} else if n > 255 {
			n = 255
		}
		return uint32(n)
	}
	return ch(c>>16&255)<<16 | ch(c>>8&255)<<8 | ch(c&255)
}

func dist(a, b uint32) int {
	dr := int(a>>16&255) - int(b>>16&255)
	dg := int(a>>8&255) - int(b>>8&255)
	db := int(a&255) - int(b&255)
	return 3*dr*dr + 4*dg*dg + 2*db*db
}

func nearest(pal []uint32, c uint32) int {
	best, bd := 0, 1<<62
	for i, p := range pal {
		if d := dist(p, c); d < bd {
			best, bd = i, d
			if d == 0 {
				break
			}
		}
	}
	return best
}

func (e *encoder) nearestPen(c uint32) int {
	k := c>>9&0x7C00 | c>>6&0x3E0 | c>>3&0x1F
	if v := e.penCache[k]; v >= 0 {
		return int(v)
	}
	p := nearest(e.pens, c)
	e.penCache[k] = int16(p)
	return p
}

// medianCut reduces a histogram to at most n colours (each box's mean, weighted by count).
// exactColours: the n most frequent colours of hist (the most pixels first; ties by colour, for a stable palette)
func exactColours(hist map[uint32]int, n int) []uint32 {
	all := make([]uint32, 0, len(hist))
	for c := range hist {
		all = append(all, c)
	}
	sort.Slice(all, func(i, j int) bool {
		if hist[all[i]] != hist[all[j]] {
			return hist[all[i]] > hist[all[j]]
		}
		return all[i] < all[j]
	})
	if len(all) > n {
		all = all[:n]
	}
	return all
}

func medianCut(hist map[uint32]int, n int) []uint32 {
	type cc struct {
		c uint32
		k int
	}
	all := make([]cc, 0, len(hist))
	for c, k := range hist {
		all = append(all, cc{c, k})
	}
	type box struct {
		s     []cc
		score int
		ch    uint
	}
	measure := func(s []cc) box {
		var lo, hi [3]int
		lo = [3]int{255, 255, 255}
		tot := 0
		for _, v := range s {
			for i, sh := range []uint{16, 8, 0} {
				x := int(v.c >> sh & 255)
				lo[i] = min(lo[i], x)
				hi[i] = max(hi[i], x)
			}
			tot += v.k
		}
		best, br := uint(16), -1
		for i, sh := range []uint{16, 8, 0} {
			if r := hi[i] - lo[i]; r > br {
				best, br = sh, r
			}
		}
		if len(s) < 2 {
			br = -1
		}
		return box{s, br * isqrt(tot), best}
	}
	boxes := []box{measure(all)}
	for len(boxes) < n {
		bi := -1
		for i, b := range boxes {
			if b.score > 0 && (bi < 0 || b.score > boxes[bi].score) {
				bi = i
			}
		}
		if bi < 0 {
			break
		}
		b := boxes[bi]
		sh := b.ch
		sort.Slice(b.s, func(i, j int) bool { return b.s[i].c>>sh&255 < b.s[j].c>>sh&255 })
		tot := 0
		for _, v := range b.s {
			tot += v.k
		}
		acc, cut := 0, 1
		for i, v := range b.s {
			acc += v.k
			if acc*2 >= tot {
				cut = i + 1
				break
			}
		}
		if cut >= len(b.s) {
			cut = len(b.s) - 1
		}
		boxes[bi] = measure(b.s[:cut])
		boxes = append(boxes, measure(b.s[cut:]))
	}
	pal := make([]uint32, 0, len(boxes))
	for _, b := range boxes {
		var r, g, bl, t int
		for _, v := range b.s {
			r += int(v.c>>16&255) * v.k
			g += int(v.c>>8&255) * v.k
			bl += int(v.c&255) * v.k
			t += v.k
		}
		if t == 0 {
			continue
		}
		pal = append(pal, uint32((r+t/2)/t)<<16|uint32((g+t/2)/t)<<8|uint32((bl+t/2)/t))
	}
	return pal
}

func isqrt(v int) int {
	r := 1
	for r*r < v {
		r++
	}
	return r
}

// packBits: c 0-127 then c+1 literal bytes; c 129-255 then one byte repeated 257-c times (128 never).
func packBits(p []byte) []byte {
	out := make([]byte, 0, len(p)/2+16)
	i := 0
	for i < len(p) {
		j := i + 1
		for j < len(p) && p[j] == p[i] && j-i < 128 {
			j++
		}
		if j-i >= 3 {
			out = append(out, byte(257-(j-i)), p[i])
			i = j
			continue
		}
		s := i
		for i < len(p) && i-s < 128 {
			if i+2 < len(p) && p[i] == p[i+1] && p[i] == p[i+2] {
				break
			}
			i++
		}
		out = append(out, byte(i-s-1))
		out = append(out, p[s:i]...)
	}
	return out
}

// unpackBits is the client's decoder (the Amiga's is C; this one for the tests and the PC's test client).
func unpackBits(p []byte, n int) ([]byte, bool) {
	out := make([]byte, 0, n)
	for i := 0; i < len(p); {
		c := int(p[i])
		i++
		if c < 128 {
			if i+c+1 > len(p) || len(out)+c+1 > n {
				return out, false
			}
			out = append(out, p[i:i+c+1]...)
			i += c + 1
		} else if c > 128 {
			k := 257 - c
			if i >= len(p) || len(out)+k > n {
				return out, false
			}
			for ; k > 0; k-- {
				out = append(out, p[i])
			}
			i++
		} else {
			return out, false
		}
	}
	return out, len(out) == n
}

// paint puts what a rectangle's message makes the client show into shown (col(i): the i-th pixel of r, row by row)
func (e *encoder) paint(r rect, col func(int) uint32) {
	if e.shown == nil {
		return
	}
	for y := 0; y < r.h; y++ {
		o := (r.y+y)*e.shown.w + r.x
		for x := 0; x < r.w; x++ {
			e.shown.px[o+x] = col(y*r.w + x)
		}
	}
}
