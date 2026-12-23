// SPDX-License-Identifier: GPL-2.0-only
// zenith-render's own tests: the runs' coding both ways, the encoder's frames decoded by the test client's code give
// back the picture (exactly, or the nearest palette colours), a scroll is a copy and a strip, and a broken stream
// is refused. ZWR_PNG=FILE prints the coded sizes of a picture (a measure, not a test).
package main

import (
	"bytes"
	"image/png"
	"math/rand"
	"os"
	"path/filepath"
	"strconv"
	"testing"
)

func TestPackBits(t *testing.T) {
	rng := rand.New(rand.NewSource(1))
	for n := 0; n < 2000; n++ {
		l := rng.Intn(700)
		p := make([]byte, l)
		for i := range p {
			switch rng.Intn(3) {
			case 0:
				p[i] = byte(rng.Intn(4))
			case 1:
				if i > 0 {
					p[i] = p[i-1]
				}
			default:
				p[i] = byte(rng.Intn(256))
			}
		}
		c := packBits(p)
		for i := 0; i < len(c); {
			if c[i] == 128 {
				t.Fatalf("128 sent")
			}
			if c[i] < 128 {
				i += int(c[i]) + 2
			} else {
				i += 2
			}
		}
		d, ok := unpackBits(c, l)
		if !ok || !bytes.Equal(d, p) {
			t.Fatalf("round trip failed at length %d", l)
		}
	}
	if _, ok := unpackBits([]byte{5, 1, 2}, 10); ok {
		t.Fatal("a short literal accepted")
	}
	if _, ok := unpackBits([]byte{200, 1}, 10); ok {
		t.Fatal("a run past the end accepted")
	}
}

// apply runs messages through the test client's decoder
func apply(t *testing.T, c *tclient, msgs [][]byte, w, h int) {
	t.Helper()
	fr := newMsg(S_FRAME)
	fr.u32(1)
	fr.u16(w)
	fr.u16(h)
	for i := 0; i < 4; i++ {
		fr.u32(0)
	}
	all := append([][]byte{fr.done()}, msgs...)
	for _, m := range all {
		typ, p, err := readMsg(bytes.NewReader(m), maxMessage)
		if err != nil {
			t.Fatal(err)
		}
		if err := c.handle(typ, p); err != nil {
			t.Fatal(err)
		}
	}
}

func synth(w, h, seed int, photo bool) *picture {
	p := newPicture(w, h)
	rng := rand.New(rand.NewSource(int64(seed)))
	for y := 0; y < h; y++ {
		for x := 0; x < w; x++ {
			c := uint32(0xF8F8F0)
			if (x/7+y/11)%5 == 0 {
				c = uint32(rng.Intn(8)) * 0x202020
			}
			if photo && x > w/2 && y > h/3 {
				c = uint32(x*255/w)<<16 | uint32(y*255/h)<<8 | uint32(rng.Intn(256))
			}
			p.px[y*w+x] = c
		}
	}
	return p
}

func TestEncoderExact(t *testing.T) {
	w, h := 200, 150
	pic := synth(w, h, 1, false)
	e := newEncoder(0, nil, 256, true, 4096)
	c := &tclient{}
	apply(t, c, e.frame(pic, 0, 0), w, h)
	if !equalPx(c.pic.px, pic.px) {
		t.Fatal("a text-like picture not exact")
	}
	// nothing changed: nothing sent
	if m := e.frame(pic, 0, 0); len(m) != 0 {
		t.Fatalf("%d messages for no change", len(m))
	}
	// one pixel changed: one small rectangle
	pic.px[77*w+33] = 0x123456
	m := e.frame(pic, 0, 0)
	if len(m) != 1 {
		t.Fatalf("%d messages for one pixel", len(m))
	}
	apply(t, c, m, w, h)
	if !equalPx(c.pic.px, pic.px) {
		t.Fatal("one pixel not right")
	}
}

func TestEncoderScroll(t *testing.T) {
	w, h := 160, 200
	page := synth(w, 1000, 3, false)
	view := func(y int) *picture {
		p := newPicture(w, h)
		copy(p.px, page.px[y*w:(y+h)*w])
		return p
	}
	e := newEncoder(0, nil, 256, false, 8192)
	c := &tclient{}
	apply(t, c, e.frame(view(0), 0, 0), w, h)
	m := e.frame(view(60), 0, 60)
	if len(m) == 0 || m[0][4] != S_COPY {
		t.Fatal("a scroll without a copy")
	}
	apply(t, c, m, w, h)
	if !equalPx(c.pic.px, view(60).px) {
		t.Fatal("the scrolled view not right")
	}
	strip := 0
	for _, b := range m[1:] {
		r := &msgReader{b: b[5:]}
		r.s16()
		y := r.s16()
		r.u16()
		hh := r.u16()
		if y < h-60 {
			t.Fatalf("a rectangle above the new strip (y %d)", y)
		}
		strip += hh
	}
	m = e.frame(view(20), 0, -40)
	apply(t, c, m, w, h)
	if !equalPx(c.pic.px, view(20).px) {
		t.Fatal("scrolled back up: not right")
	}
}

func TestEncoderPhotoAndPens(t *testing.T) {
	w, h := 180, 120
	pic := synth(w, h, 2, true)
	for _, mode := range []int{0, 1} {
		var pens []uint32
		if mode == 1 {
			pens = testPens(16)
		}
		e := newEncoder(mode, pens, 256, true, 6000)
		c := &tclient{pens: pens}
		msgs := e.frame(pic, 0, 0)
		for _, m := range msgs {
			if len(m)-4 > 6000 {
				t.Fatalf("mode %d: a message of %d bytes past maxmsg", mode, len(m))
			}
		}
		apply(t, c, msgs, w, h)
		// every pixel near its colour (the palette's or the pens' rounding)
		bad := 0
		for i, v := range c.pic.px {
			lim := 3 * 40 * 40 * 9
			if mode == 1 {
				lim = 1 << 30
				if !inPens(v, pens) {
					bad++
				}
			}
			if dist(v, pic.px[i]) > lim {
				bad++
			}
		}
		if bad > len(pic.px)/50 {
			t.Fatalf("mode %d: %d pixels far from their colour", mode, bad)
		}
		if m := e.frame(pic, 0, 0); len(m) != 0 {
			t.Fatalf("mode %d: the same photo sent again", mode)
		}
	}
}

func inPens(v uint32, p []uint32) bool {
	for _, c := range p {
		if c == v {
			return true
		}
	}
	return false
}

func equalPx(a, b []uint32) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

func TestRejectsOutside(t *testing.T) {
	c := &tclient{}
	apply(t, c, nil, 50, 50)
	m := newMsg(S_FILL)
	m.s16(40)
	m.s16(40)
	m.u16(20)
	m.u16(5)
	m.u8(1)
	m.u8(2)
	m.u8(3)
	m.u8(0)
	b := m.done()
	if err := c.handle(b[4], b[5:]); err == nil {
		t.Fatal("a fill past the view accepted")
	}
}

func TestMeasurePNG(t *testing.T) {
	f := os.Getenv("ZWR_PNG")
	if f == "" {
		t.Skip("ZWR_PNG not set")
	}
	r, err := os.Open(f)
	if err != nil {
		t.Fatal(err)
	}
	img, err := png.Decode(r)
	if err != nil {
		t.Fatal(err)
	}
	b := img.Bounds()
	pic := toPicture(img, b.Dx(), b.Dy())
	for _, cfg := range []struct {
		mode, col int
		dither    bool
	}{{0, 256, true}, {0, 256, false}, {0, 64, true}, {0, 16, true}, {1, 16, true}, {1, 256, true}} {
		var pens []uint32
		if cfg.mode == 1 {
			pens = testPens(cfg.col)
		}
		e := newEncoder(cfg.mode, pens, cfg.col, cfg.dither, 32768)
		msgs := e.frame(pic, 0, 0)
		n := 0
		for _, m := range msgs {
			n += len(m)
		}
		t.Logf("mode %d colours %d dither %v: %d bytes (%.3f a pixel), %d messages, %d fills, %d pixel rects",
			cfg.mode, cfg.col, cfg.dither, n, float64(n)/float64(len(pic.px)), len(msgs), e.stats.fills, e.stats.rects)
	}
}

func TestLZ4(t *testing.T) {
	rng := rand.New(rand.NewSource(7))
	for n := 0; n < 3000; n++ {
		l := rng.Intn(3000)
		p := make([]byte, l)
		for i := range p {
			switch rng.Intn(4) {
			case 0:
				p[i] = byte(rng.Intn(3))
			case 1:
				if i > 40 {
					p[i] = p[i-37]
				}
			case 2:
				if i > 0 {
					p[i] = p[i-1]
				}
			default:
				p[i] = byte(rng.Intn(256))
			}
		}
		c := lz4Block(p)
		d, ok := unlz4(c, l)
		if !ok || !bytes.Equal(d, p) {
			t.Fatalf("round trip failed at length %d", l)
		}
	}
	for n := 0; n < 2000; n++ { // garbage never decodes past n
		g := make([]byte, rng.Intn(64))
		rng.Read(g)
		if d, _ := unlz4(g, 100); len(d) > 100 {
			t.Fatal("decoded past the end")
		}
	}
}

// ZWR_VECTORS=DIR writes coded buffers for the Amiga decoder's host test (tools/host/zrdec-test.sh): for each, a file
// N.raw (the bytes), N.runs and N.lz4 (their codings)
func TestVectors(t *testing.T) {
	d := os.Getenv("ZWR_VECTORS")
	if d == "" {
		t.Skip("ZWR_VECTORS not set")
	}
	rng := rand.New(rand.NewSource(11))
	for n := 0; n < 300; n++ {
		l := 1 + rng.Intn(65536)
		if n%10 == 0 {
			l = 1 + rng.Intn(40)
		}
		p := make([]byte, l)
		for i := range p {
			switch rng.Intn(4) {
			case 0:
				p[i] = byte(rng.Intn(3))
			case 1:
				if i > 300 {
					p[i] = p[i-1-rng.Intn(300)]
				}
			case 2:
				if i > 0 {
					p[i] = p[i-1]
				}
			default:
				p[i] = byte(rng.Intn(256))
			}
		}
		base := filepath.Join(d, strconv.Itoa(n))
		os.WriteFile(base+".raw", p, 0o644)
		os.WriteFile(base+".runs", packBits(p), 0o644)
		os.WriteFile(base+".lz4", lz4Block(p), 0o644)
	}
}

func TestRefresh(t *testing.T) {
	w, h := 120, 80
	pic := synth(w, h, 5, false)
	e := newEncoder(0, nil, 256, false, 8192)
	c := &tclient{}
	apply(t, c, e.frame(pic, 0, 0), w, h)
	for i := range c.pic.px[:w*10] {
		c.pic.px[i] = 0x123456 // the client lost its top rows (an expose)
	}
	e.refresh(rect{0, 0, w, 10})
	m := e.frame(pic, 0, 0)
	if len(m) == 0 {
		t.Fatal("a refresh sent nothing")
	}
	apply(t, c, m, w, h)
	if !equalPx(c.pic.px, pic.px) {
		t.Fatal("the refreshed part not right")
	}
}

// an overlay that fades in over a page (a cookie dialog's dimming), frame after frame, with scrolls between: the
// client's picture must be exactly what the encoder says it shows, and that the page within the palette's rounding
func TestOverlayFade(t *testing.T) {
	w, h := 200, 160
	base := synth(w, 400, 9, true)
	for _, mode := range []int{0, 1} {
		var pens []uint32
		if mode == 1 {
			pens = testPens(16)
		}
		e := newEncoder(mode, pens, 256, true, 4096)
		c := &tclient{pens: pens}
		sy := 0
		for step := 0; step <= 10; step++ {
			p := newPicture(w, h)
			copy(p.px, base.px[sy*w:(sy+h)*w])
			a := step * 25 // the overlay's opacity in per cent of 250
			for y := 0; y < h; y++ {
				for x := 0; x < w; x++ {
					v := p.px[y*w+x]
					if x > 30 && x < 170 && y > 20 && y < 140 {
						v = 0xFFFFFF // the dialog
						if (x+y*3)%17 == 0 {
							v = 0x202020 // its text
						}
					}
					ch := func(sh uint) uint32 {
						return uint32(int(v>>sh&255) * (250 - a) / 250)
					}
					if !(x > 30 && x < 170 && y > 20 && y < 140) {
						v = ch(16)<<16 | ch(8)<<8 | ch(0)
					}
					p.px[y*w+x] = v
				}
			}
			dy := 0
			if step == 4 || step == 7 {
				dy = 24
				sy += 24
				copy(p.px, base.px[sy*w:(sy+h)*w]) // (a scroll: the overlay's frame drawn again next step)
			}
			apply(t, c, e.frame(p, 0, dy), w, h)
			if !equalPx(c.pic.px, e.shown.px) {
				bad := 0
				for i := range c.pic.px {
					if c.pic.px[i] != e.shown.px[i] {
						bad++
					}
				}
				t.Fatalf("mode %d step %d: the client's picture differs from what the encoder says it shows (%d pixels)", mode, step, bad)
			}
		}
	}
}

// (D124) a rectangle of more than 256 colours (a gradient beside text on a flat page): the page's background and its
// text come out exactly, never a shade off or dithered (FS-UAE 2026-12-22: a files page showed lighter tiles)
func TestFlatStaysExact(t *testing.T) {
	w, h := 160, 64
	pic := newPicture(w, h)
	for y := 0; y < h; y++ {
		for x := 0; x < w; x++ {
			c := uint32(0xFDFDF8)
			if x >= 80 { // a gradient of 80 x 64 colours
				c = uint32(x*3)<<16 | uint32(y*4)<<8 | uint32((x+y)&255)
			} else if (x/3+y)%7 == 0 {
				c = 0x222222 // text
			} else if (x+2*y)%5 == 0 { // anti-aliased edges: the background blended with three inks, 64 levels each
				ink := []uint32{0x222222, 0x1A0DAB, 0x660099}[(x+y)%3]
				a := uint32((x*7 + y*13) % 64)
				mix := func(sh uint) uint32 {
					return ((0xFDFDF8>>sh&255)*(64-a) + (ink>>sh&255)*a) / 64
				}
				c = mix(16)<<16 | mix(8)<<8 | mix(0)
			}
			pic.px[y*w+x] = c
		}
	}
	e := newEncoder(0, nil, 256, true, 32768)
	c := &tclient{}
	apply(t, c, e.frame(pic, 0, 0), w, h)
	for y := 0; y < h; y++ {
		for x := 0; x < 80; x++ {
			if p := pic.px[y*w+x]; (p == 0xFDFDF8 || p == 0x222222) && c.pic.px[y*w+x] != p {
				t.Fatalf("%d,%d: %06x, the page's %06x", x, y, c.pic.px[y*w+x], pic.px[y*w+x])
			}
		}
	}
}
