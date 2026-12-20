// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: the PC's test client (-client) and the round-trip measure (-ping). The client does what the Amiga's
// viewer does, in Go: the hello and the token's proof, every frame decoded into a picture of its own and
// acknowledged, the maps kept; then the steps of -script, and the picture written as PNG. Its figures (bytes, frames,
// times) are what tools/render-host-test.sh checks and measures.
package main

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"image/png"
	"net"
	"os"
	"sort"
	"strconv"
	"strings"
	"time"
)

func hostPort(a string) string {
	if _, _, err := net.SplitHostPort(a); err == nil {
		return a
	}
	return net.JoinHostPort(a, strconv.Itoa(defaultPort))
}

func runPing(addr string) int {
	c, err := net.DialTimeout("tcp", hostPort(addr), 5*time.Second)
	if err != nil {
		fmt.Fprintf(os.Stderr, "zenith-render: %s: %v\n", addr, err)
		return 1
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(10 * time.Second))
	br := bufio.NewReader(c)
	t, p, err := readMsg(br, 4096)
	if err != nil || t != S_HELLO {
		fmt.Fprintf(os.Stderr, "zenith-render: %s: not a render server\n", addr)
		return 1
	}
	r := &msgReader{b: p}
	r.u32()
	v := r.u16()
	r.u16()
	r.take(16)
	name := r.text()
	var rtts []time.Duration
	for i := 0; i < 3; i++ {
		m := newMsg(C_PING)
		m.u32(uint32(i + 1))
		t0 := time.Now()
		c.Write(m.done())
		t, p, err := readMsg(br, 4096)
		if err != nil || t != S_PONG {
			fmt.Fprintf(os.Stderr, "zenith-render: %s: no answer to a ping\n", addr)
			return 1
		}
		rtts = append(rtts, time.Since(t0))
		_ = p
	}
	sort.Slice(rtts, func(i, j int) bool { return rtts[i] < rtts[j] })
	fmt.Printf("%s: %s, protocol %d, round trip %.2f ms (median of 3)\n", addr, name, v, float64(rtts[1].Microseconds())/1000)
	return 0
}

type tclient struct {
	c       net.Conn
	br      *bufio.Reader
	pic     *picture
	pens    []uint32
	links   []tlink
	fields  []tfield
	url     string
	title   string
	flags   int
	frames  int
	bytes   int
	fbytes  []int
	copies  int
	rects   int
	fills   int
	inFrame bool
	fb      int
	status  string
	errors  []string
	dialogs []string
	lastEnd time.Time
}

type tlink struct {
	x, y, w, h int
	url        string
}
type tfield struct {
	id, x, y, w, h, kind, flags int
	value                       string
}

func (t *tclient) send(b []byte) error {
	_, err := t.c.Write(b)
	return err
}

// pump reads messages until the deadline; done(t) true stops it early
func (t *tclient) pump(d time.Duration, done func() bool) error {
	end := time.Now().Add(d)
	for {
		if done != nil && done() {
			return nil
		}
		if time.Now().After(end) {
			return nil
		}
		t.c.SetReadDeadline(time.Now().Add(100 * time.Millisecond))
		typ, p, err := readMsg(t.br, maxMessage)
		if err != nil {
			var ne net.Error
			if errors.As(err, &ne) && ne.Timeout() {
				continue
			}
			return err
		}
		if err := t.handle(typ, p); err != nil {
			return err
		}
	}
}

func (t *tclient) handle(typ byte, p []byte) error {
	r := &msgReader{b: p}
	n := len(p) + 5
	t.bytes += n
	if t.inFrame {
		t.fb += n
	}
	switch typ {
	case S_FRAME:
		r.u32()
		w, h := r.u16(), r.u16()
		if t.pic == nil || t.pic.w != w || t.pic.h != h {
			t.pic = newPicture(w, h)
		}
		t.inFrame, t.fb = true, n
	case S_FILL:
		x, y, w, h := r.s16(), r.s16(), r.u16(), r.u16()
		c := r.take(3)
		col := uint32(c[0])<<16 | uint32(c[1])<<8 | uint32(c[2])
		if t.pens != nil {
			col = t.pens[c[0]]
		}
		if err := t.check(x, y, w, h); err != nil {
			return err
		}
		for yy := y; yy < y+h; yy++ {
			for xx := x; xx < x+w; xx++ {
				t.pic.px[yy*t.pic.w+xx] = col
			}
		}
		t.fills++
	case S_COPY:
		sx, sy, w, h, dx, dy := r.s16(), r.s16(), r.u16(), r.u16(), r.s16(), r.s16()
		if err := t.check(sx, sy, w, h); err != nil {
			return err
		}
		if err := t.check(dx, dy, w, h); err != nil {
			return err
		}
		tmp := make([]uint32, w*h)
		for yy := 0; yy < h; yy++ {
			copy(tmp[yy*w:], t.pic.px[(sy+yy)*t.pic.w+sx:][:w])
		}
		for yy := 0; yy < h; yy++ {
			copy(t.pic.px[(dy+yy)*t.pic.w+dx:][:w], tmp[yy*w:(yy+1)*w])
		}
		t.copies++
	case S_PIXELS:
		x, y, w, h := r.s16(), r.s16(), r.u16(), r.u16()
		coding := r.u8()
		r.u8()
		nc := r.u16()
		pal := make([]uint32, nc)
		for i := range pal {
			c := r.take(3)
			pal[i] = uint32(c[0])<<16 | uint32(c[1])<<8 | uint32(c[2])
		}
		if nc == 0 {
			pal = t.pens
		}
		ln := int(r.u32())
		data := r.take(ln)
		if r.err() != nil {
			return r.err()
		}
		if err := t.check(x, y, w, h); err != nil {
			return err
		}
		var idx []byte
		if coding == 1 || coding == 2 {
			var ok bool
			if coding == 1 {
				idx, ok = unpackBits(data, w*h)
			} else {
				idx, ok = unlz4(data, w*h)
			}
			if !ok {
				return errors.New("a broken run")
			}
		} else {
			if len(data) != w*h {
				return errors.New("raw bytes of the wrong length")
			}
			idx = data
		}
		for yy := 0; yy < h; yy++ {
			for xx := 0; xx < w; xx++ {
				k := int(idx[yy*w+xx])
				if k >= len(pal) {
					return errors.New("a colour past the palette")
				}
				t.pic.px[(y+yy)*t.pic.w+x+xx] = pal[k]
			}
		}
		t.rects++
	case S_END:
		id := r.u32()
		t.inFrame = false
		t.frames++
		t.fbytes = append(t.fbytes, t.fb)
		t.lastEnd = time.Now()
		m := newMsg(C_ACK)
		m.u32(id)
		return t.send(m.done())
	case S_LINKS:
		k := r.u16()
		t.links = t.links[:0]
		for i := 0; i < k; i++ {
			t.links = append(t.links, tlink{r.s16(), r.s16(), r.u16(), r.u16(), r.text()})
		}
	case S_FIELDS:
		k := r.u16()
		t.fields = t.fields[:0]
		for i := 0; i < k; i++ {
			f := tfield{id: r.u16(), x: r.s16(), y: r.s16(), w: r.u16(), h: r.u16(), kind: r.u8(), flags: r.u8()}
			r.u16()
			r.take(7)
			f.value = r.text()
			t.fields = append(t.fields, f)
		}
	case S_STATE:
		t.flags = r.u8()
		t.url = r.text()
		t.title = r.text()
	case S_STATUS:
		t.status = r.text()
	case S_ERROR:
		r.u8()
		t.errors = append(t.errors, r.text())
	case S_DIALOG:
		r.u8()
		t.dialogs = append(t.dialogs, r.text())
	case S_BYE:
		return errors.New("the server said goodbye: " + r.text())
	}
	return r.err()
}

func (t *tclient) check(x, y, w, h int) error {
	if t.pic == nil || x < 0 || y < 0 || w < 1 || h < 1 || x+w > t.pic.w || y+h > t.pic.h {
		return fmt.Errorf("a rectangle outside the view: %d,%d %dx%d", x, y, w, h)
	}
	return nil
}

// settled: not loading and no frame for 1.5 s
func (t *tclient) settled() bool {
	return t.flags&1 == 0 && t.frames > 0 && time.Since(t.lastEnd) > 1500*time.Millisecond
}

func (t *tclient) writePNG(path string) error { return writePNG(path, t.pic) }

// a chip screen's pens for -pens (a 16-pen desktop look and grey ramp; enough to test mode 1)
func testPens(n int) []uint32 {
	base := []uint32{0xAAAAAA, 0x000000, 0xFFFFFF, 0x6688BB, 0x999999, 0x555555, 0xDDDDDD, 0xBB4444,
		0x44AA44, 0x4466CC, 0xEEDD55, 0x333333, 0x777777, 0xCCCCCC, 0x224488, 0xFF8844}
	var p []uint32
	for i := 0; i < n; i++ {
		if i < len(base) {
			p = append(p, base[i])
		} else {
			// a 6x6x6 cube for the rest
			k := i - len(base)
			p = append(p, uint32(k/36%6*51)<<16|uint32(k/6%6*51)<<8|uint32(k%6*51))
		}
	}
	return p
}

func runClient(addr, token, url, out, size, script string, pens int, jsonOut bool, ref string) int {
	fail := func(f string, a ...any) int {
		fmt.Fprintf(os.Stderr, "zenith-render: "+f+"\n", a...)
		return 1
	}
	var w, h int
	if _, err := fmt.Sscanf(size, "%dx%d", &w, &h); err != nil {
		return fail("-size %s: WxH", size)
	}
	c, err := net.DialTimeout("tcp", hostPort(addr), 5*time.Second)
	if err != nil {
		return fail("%s: %v", addr, err)
	}
	defer c.Close()
	t := &tclient{c: c, br: bufio.NewReaderSize(c, 256<<10)}
	c.SetReadDeadline(time.Now().Add(10 * time.Second))
	typ, p, err := readMsg(t.br, 4096)
	if err != nil || typ != S_HELLO {
		return fail("%s: not a render server", addr)
	}
	r := &msgReader{b: p}
	r.u32()
	r.u16()
	r.u16()
	nonce := append([]byte{}, r.take(16)...)
	m := newMsg(C_HELLO)
	m.u32(magicClient)
	m.u16(protoVersion)
	m.u16(3)
	m.bytes(proof(token, nonce))
	m.u16(w)
	m.u16(h)
	if pens > 0 {
		t.pens = testPens(pens)
		m.u8(1)
		m.u16(pens)
		for _, c := range t.pens {
			m.u8(int(c >> 16))
			m.u8(int(c >> 8 & 255))
			m.u8(int(c & 255))
		}
	} else {
		m.u8(0)
		m.u16(256)
	}
	m.u32(32768)
	m.u16(100)
	m.u8(5)
	m.u8(optDither | optLinks | optFields | optLocal)
	m.text("en")
	m.text("zenith-render test client")
	t0 := time.Now()
	t.send(m.done())
	typ, p, err = readMsg(t.br, 4096)
	if err != nil {
		return fail("the hello: %v", err)
	}
	if typ == S_REFUSE {
		r := &msgReader{b: p}
		r.u8()
		return fail("refused: %s", r.text())
	}
	if typ != S_WELCOME {
		return fail("the hello: message %d", typ)
	}
	o := newMsg(C_OPEN)
	o.text(url)
	t.send(o.done())
	res := map[string]any{}
	if err := t.pump(60*time.Second, t.settled); err != nil {
		return fail("%v", err)
	}
	res["first_ms"] = time.Since(t0).Milliseconds()
	res["first_bytes"] = t.bytes
	res["first_frames"] = t.frames
	res["url"] = t.url
	res["title"] = t.title
	var steps []map[string]any
	if script != "" {
		for _, st := range strings.Split(script, ";") {
			f := strings.Fields(st)
			if len(f) == 0 {
				continue
			}
			b0, fr0 := t.bytes, t.frames
			s0 := time.Now()
			url0 := t.url
			step := map[string]any{"step": st}
			switch f[0] {
			case "click":
				x, _ := strconv.Atoi(f[1])
				y, _ := strconv.Atoi(f[2])
				for _, k := range []int{2, 3} {
					pm := newMsg(C_POINTER)
					pm.u8(k)
					pm.u8(0)
					pm.u16(0)
					pm.s16(x)
					pm.s16(y)
					t.send(pm.done())
				}
			case "clicklink": // the first link whose address contains the text
				for _, l := range t.links {
					if strings.Contains(l.url, f[1]) {
						step["at"] = []int{l.x + l.w/2, l.y + l.h/2}
						for _, k := range []int{2, 3} {
							pm := newMsg(C_POINTER)
							pm.u8(k)
							pm.u8(0)
							pm.u16(0)
							pm.s16(l.x + l.w/2)
							pm.s16(l.y + l.h/2)
							t.send(pm.done())
						}
						break
					}
				}
			case "type": // type N TEXT: the Nth field of the map (0 the first), the whole value, Return
				i, _ := strconv.Atoi(f[1])
				if i < len(t.fields) {
					fm := newMsg(C_FIELD)
					fm.u16(t.fields[i].id)
					fm.u8(0)
					fm.text(strings.Join(f[2:], " "))
					t.send(fm.done())
				} else {
					step["error"] = "no such field"
				}
			case "scroll":
				dy, _ := strconv.Atoi(f[1])
				sm := newMsg(C_SCROLL)
				sm.s16(w / 2)
				sm.s16(h / 2)
				sm.s16(0)
				sm.s16(dy)
				t.send(sm.done())
			case "wait":
				ms, _ := strconv.Atoi(f[1])
				t.pump(time.Duration(ms)*time.Millisecond, nil)
				continue
			case "png":
				t.writePNG(f[1])
				continue
			}
			firstFrame := time.Duration(0)
			fr := t.frames
			t.pump(30*time.Second, func() bool {
				if firstFrame == 0 && t.frames > fr {
					firstFrame = time.Since(s0)
				}
				return t.frames > fr0 && t.settled()
			})
			step["first_frame_ms"] = firstFrame.Milliseconds()
			step["bytes"] = t.bytes - b0
			step["frames"] = t.frames - fr0
			step["url"] = t.url
			step["url_changed"] = t.url != url0
			var vals []string
			for _, fd := range t.fields {
				vals = append(vals, fd.value)
			}
			step["fields"] = vals
			steps = append(steps, step)
		}
	}
	res["steps"] = steps
	res["frames"] = t.frames
	res["bytes"] = t.bytes
	res["copies"] = t.copies
	res["rects"] = t.rects
	res["fills"] = t.fills
	res["links"] = len(t.links)
	res["fields"] = len(t.fields)
	res["errors"] = t.errors
	res["frame_bytes"] = t.fbytes
	if out != "" && t.pic != nil {
		if err := t.writePNG(out); err != nil {
			return fail("%s: %v", out, err)
		}
	}
	if ref != "" && t.pic != nil {
		bad, tiles, err := comparePNG(t.pic, ref, 48)
		if err != nil {
			return fail("%s: %v", ref, err)
		}
		res["ref_bad"] = bad     // pixels more than a palette's rounding away from Firefox's
		res["ref_tiles"] = tiles // tiles holding them
		if sh := strings.TrimSuffix(ref, "-last.png") + "-shown.png"; sh != ref {
			if bad, tiles, err := comparePNG(t.pic, sh, 0); err == nil {
				res["shown_bad"] = bad // pixels not what the server says the client shows: stale or wrong
				res["shown_tiles"] = tiles
			}
		}
	}
	bye := newMsg(C_BYE)
	t.send(bye.done())
	if jsonOut {
		b, _ := json.MarshalIndent(res, "", "  ")
		fmt.Println(string(b))
	} else {
		fmt.Printf("%s %q: first view %d ms, %d bytes in %d frames; links %d, fields %d\n", t.url, t.title,
			res["first_ms"], res["first_bytes"], res["first_frames"], len(t.links), len(t.fields))
		for _, s := range steps {
			fmt.Printf("  %v\n", s)
		}
	}
	return 0
}

// comparePNG: the client's picture against a PNG -> pixels off by more than tol in a channel, and the 16 x 16 tiles
// holding any such pixel
func comparePNG(p *picture, file string, tol int) (int, int, error) {
	f, err := os.Open(file)
	if err != nil {
		return 0, 0, err
	}
	defer f.Close()
	img, err := png.Decode(f)
	if err != nil {
		return 0, 0, err
	}
	q := toPicture(img, p.w, p.h)
	bad := 0
	tiles := map[int]bool{}
	for i := range p.px {
		a, b := p.px[i], q.px[i]
		d := 0
		for _, sh := range []uint{16, 8, 0} {
			x := int(a>>sh&255) - int(b>>sh&255)
			if x < 0 {
				x = -x
			}
			d = max(d, x)
		}
		if d > tol {
			bad++
			tiles[(i/p.w/16)*1000+(i%p.w)/16] = true
		}
	}
	return bad, len(tiles), nil
}
