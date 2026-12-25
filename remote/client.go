// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: the PC's test client (-client) and the round-trip measure (-ping). The client does what the Amiga's
// viewer does, in Go: the hello and the token's proof, every frame decoded into a picture of its own and
// acknowledged, the maps kept; then the steps of -script, and the picture written as PNG. Its figures (bytes, frames,
// times) are what tools/render-host-test.sh checks and measures.
package main

import (
	"bufio"
	crand "crypto/rand"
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

// clientOpts: what D124 added to the test client
type clientOpts struct {
	seal     string // "", "private", "all"
	scale    int
	download string // the folder downloads go to
	upload   string // the file a page's field (or a drop) gets
	sound    int    // 1 8-bit, 2 ADPCM
	rate     int    // C_HELLO's update rate
	moving   bool   // the page never settles (an animation): the steps begin after 3 s
}

type tclient struct {
	co        clientOpts
	sealOut   *sealer
	sealIn    *sealer
	seal      int
	scale     int
	dlFiles   map[uint32]*os.File
	dlNames   map[uint32]string
	dlDone    []map[string]any
	clip      []string
	asks      int
	sound     int // S_SOUND's state
	soundW    string
	pieces    int
	pcm       []int16 // the first second of sound decoded (the tests' frequency)
	audioAt   []uint32
	adpcm     [2]adpcmState
	frameAt   []uint32
	lastFrame uint32
	c         net.Conn
	br        *bufio.Reader
	pic       *picture
	pens      []uint32
	links     []tlink
	fields    []tfield
	url       string
	title     string
	flags     int
	frames    int
	bytes     int
	fbytes    []int
	copies    int
	rects     int
	fills     int
	inFrame   bool
	fb        int
	status    string
	errors    []string
	dialogs   []string
	lastEnd   time.Time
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
	if t.sealOut != nil && sealedType(t.seal, b[4]) {
		b = t.sealOut.seal(b)
	}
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
		if typ&sealedBit != 0 {
			if t.sealIn == nil {
				return errors.New("a sealed message in an unsealed session")
			}
			if p, err = t.sealIn.open(typ, p); err != nil {
				return err
			}
			typ &^= sealedBit
		} else if t.sealIn != nil && sealedType(t.seal, typ) {
			return fmt.Errorf("an unsealed message (type %d) where a sealed one was due", typ)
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
		r.take(16)
		if len(r.b) >= 5 {
			t.frameAt = append(t.frameAt, r.u32())
			t.scale = r.u8()
		}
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
		sc := max(1, r.u8())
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
		if w%sc != 0 || h%sc != 0 {
			return errors.New("a scaled rectangle not a whole number of pixels")
		}
		x0, y0 := x, y
		w, h = w/sc, h/sc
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
		for yy := 0; yy < h*sc; yy++ {
			for xx := 0; xx < w*sc; xx++ {
				k := int(idx[yy/sc*w+xx/sc])
				if k >= len(pal) {
					return errors.New("a colour past the palette")
				}
				t.pic.px[(y0+yy)*t.pic.w+x0+xx] = pal[k]
			}
		}
		t.rects++
	case S_END:
		id := r.u32()
		t.lastFrame = id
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
	default:
		return t.handleD124(typ, r)
	}
	return r.err()
}

func (t *tclient) handleD124(typ byte, r *msgReader) error {
	switch typ {
	case S_DLBEGIN:
		id := r.u32()
		r.u32()
		r.u32()
		name := cleanName(r.text())
		if t.co.download == "" {
			m := newMsg(C_DLSTOP)
			m.u32(id)
			return t.send(m.done())
		}
		f, err := os.Create(t.co.download + "/" + name)
		if err != nil {
			return err
		}
		if t.dlFiles == nil {
			t.dlFiles, t.dlNames = map[uint32]*os.File{}, map[uint32]string{}
		}
		t.dlFiles[id], t.dlNames[id] = f, name
	case S_DLDATA:
		id := r.u32()
		f := t.dlFiles[id]
		if f == nil {
			return nil
		}
		if _, err := f.Write(r.b); err != nil {
			return err
		}
		fi, _ := f.Stat()
		m := newMsg(C_DLACK)
		m.u32(id)
		m.u32(uint32(fi.Size()))
		return t.send(m.done())
	case S_DLEND:
		id, code, hi, lo := r.u32(), r.u8(), r.u32(), r.u32()
		why := r.text()
		if f := t.dlFiles[id]; f != nil {
			f.Close()
			delete(t.dlFiles, id)
		}
		t.dlDone = append(t.dlDone, map[string]any{"name": t.dlNames[id], "code": code, "bytes": int64(hi)<<32 | int64(lo), "why": why})
	case S_FILEASK:
		id := r.u32()
		t.asks++
		if t.co.upload == "" {
			m := newMsg(C_UPBEGIN)
			m.u32(id)
			m.u8(1)
			m.s16(0)
			m.s16(0)
			m.u8(0)
			return t.send(m.done())
		}
		return t.uploadFile(id, 1, 0, 0)
	case S_CLIP:
		t.clip = append(t.clip, r.text())
	case S_SOUND:
		t.sound = r.u8()
		t.soundW = r.text()
	case S_AUDIO:
		at, coding, ch, _, frames := r.u32(), r.u8(), r.u8(), r.u16(), r.u16()
		t.pieces++
		t.audioAt = append(t.audioAt, at)
		var pcm []int16
		if coding == 1 {
			for c := 0; c < ch; c++ {
				t.adpcm[c].pred = int16(r.s16())
				t.adpcm[c].index = uint8(min(88, r.u8()))
				r.u8()
			}
			pcm = adpcmDecode(r.b, frames*ch, ch, &t.adpcm)
		} else {
			for _, b := range r.b {
				pcm = append(pcm, int16(int8(b))<<8)
			}
		}
		if len(t.pcm) < 2*11025*2 {
			t.pcm = append(t.pcm, pcm...)
		}
	}
	return r.err()
}

// uploadFile sends -upload's file: to a page's field (kind 1) or dropped at x, y (kind 2)
func (t *tclient) uploadFile(id uint32, kind, x, y int) error {
	b, err := os.ReadFile(t.co.upload)
	if err != nil {
		return err
	}
	m := newMsg(C_UPBEGIN)
	m.u32(id)
	m.u8(kind)
	m.s16(x)
	m.s16(y)
	m.u8(1)
	t.send(m.done())
	f := newMsg(C_UPFILE)
	f.u32(0)
	f.u32(uint32(len(b)))
	f.text(filepathBase(t.co.upload))
	t.send(f.done())
	for o := 0; o < len(b); o += 16 << 10 {
		d := newMsg(C_UPDATA)
		d.bytes(b[o:min(len(b), o+16<<10)])
		if err := t.send(d.done()); err != nil {
			return err
		}
	}
	e := newMsg(C_UPEND)
	e.u8(1)
	return t.send(e.done())
}

func filepathBase(p string) string {
	if i := strings.LastIndexByte(p, '/'); i >= 0 {
		return p[i+1:]
	}
	return p
}

// toneHz: the main frequency of the sound received (zero crossings of the left channel, stereo)
func (t *tclient) toneHz() float64 {
	if len(t.pcm) < 4000 {
		return 0
	}
	n, cross := 0, 0
	prev := t.pcm[0]
	for i := 2; i < len(t.pcm); i += 2 {
		v := t.pcm[i]
		if (prev < 0) != (v < 0) {
			cross++
		}
		prev = v
		n++
	}
	return float64(cross) / 2 / (float64(n) / 11025)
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

func runClient(addr, token, url, out, size, script string, pens int, jsonOut bool, ref string, co clientOpts) int {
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
	t := &tclient{c: c, br: bufio.NewReaderSize(c, 256<<10), co: co, scale: 1}
	c.SetReadDeadline(time.Now().Add(10 * time.Second))
	typ, p, err := readMsg(t.br, 4096)
	if err != nil || typ != S_HELLO {
		return fail("%s: not a render server", addr)
	}
	r := &msgReader{b: p}
	r.u32()
	if v := r.u16(); v != protoVersion {
		return fail("%s speaks protocol %d, this client %d", addr, v, protoVersion)
	}
	r.u16()
	nonce := append([]byte{}, r.take(16)...)
	cnonce := make([]byte, 16) // (new for every hello: the seal's keys hang on it)
	if _, err := crand.Read(cnonce); err != nil {
		return fail("the random source: %v", err)
	}
	m := newMsg(C_HELLO)
	m.u32(magicClient)
	m.u16(protoVersion)
	hf := 3 | cfD124
	switch co.seal {
	case "private":
		hf |= cfSealPriv
	case "all":
		hf |= cfSealAll
	}
	m.u16(hf)
	m.bytes(proof(token, nonce))
	m.bytes(cnonce)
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
	m.u8(co.rate)
	m.u8(optDither | optLinks | optFields | optLocal)
	m.text("en")
	m.text("zenith-render test client")
	m.u8(max(1, co.scale))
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
	{
		r := &msgReader{b: p}
		r.u32()
		wf := r.u16()
		if co.seal != "" && wf&(swSealPriv|swSealAll) == 0 {
			return fail("the server did not seal the link")
		}
		if wf&(swSealPriv|swSealAll) != 0 {
			t.seal = wf & (swSealPriv | swSealAll)
			t.sealOut = &sealer{key: sealKey(token, 'C', nonce, cnonce)}
			t.sealIn = &sealer{key: sealKey(token, 'S', nonce, cnonce)}
		}
	}
	if co.sound > 0 {
		sm := newMsg(C_SOUND)
		sm.u8(1)
		sm.u16(11025)
		sm.u8(2)
		sm.u8(co.sound - 1)
		t.send(sm.done())
	}
	o := newMsg(C_OPEN)
	o.text(url)
	t.send(o.done())
	res := map[string]any{}
	first := 60 * time.Second
	if co.moving {
		first = 3 * time.Second
	}
	if err := t.pump(first, t.settled); err != nil {
		return fail("%v", err)
	}
	f0, at0 := t.frames, len(t.frameAt)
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
			case "drop": // drop X Y: -upload's file dropped there
				x, _ := strconv.Atoi(f[1])
				y, _ := strconv.Atoi(f[2])
				if err := t.uploadFile(0, 2, x, y); err != nil {
					step["error"] = err.Error()
				}
			case "copy", "cut":
				cm := newMsg(C_CLIP)
				cm.u8(map[string]int{"copy": 1, "cut": 3}[f[0]])
				t.send(cm.done())
				n0 := len(t.clip)
				t.pump(5*time.Second, func() bool { return len(t.clip) > n0 })
				if len(t.clip) > n0 {
					step["clip"] = t.clip[len(t.clip)-1]
				}
				steps = append(steps, step)
				continue
			case "clickfield": // clickfield N: a click in the Nth field of the map
				i, _ := strconv.Atoi(f[1])
				if i >= len(t.fields) {
					step["error"] = "no such field"
					break
				}
				fd := t.fields[i]
				for _, k := range []int{2, 3} {
					pm := newMsg(C_POINTER)
					pm.u8(k)
					pm.u8(0)
					pm.u16(0)
					pm.s16(fd.x + fd.w/2)
					pm.s16(fd.y + fd.h/2)
					t.send(pm.done())
				}
			case "paste": // paste TEXT
				cm := newMsg(C_CLIP)
				cm.u8(2)
				cm.text(strings.Join(f[1:], " "))
				t.send(cm.done())
			case "keys": // keys CODE...: each pressed and released (C_KEYEV), a code a character or 0x10000+n
				for _, k := range f[1:] {
					v, err := strconv.ParseUint(k, 0, 32)
					if err != nil {
						v = uint64([]rune(k)[0])
					}
					for _, op := range []int{1, 2} {
						km := newMsg(C_KEYEV)
						km.u8(op)
						km.u32(uint32(v))
						km.u16(0)
						t.send(km.done())
					}
				}
			case "scale": // scale N: C_SCALE
				v, _ := strconv.Atoi(f[1])
				sm := newMsg(C_SCALE)
				sm.u8(v)
				t.send(sm.done())
			case "dlwait": // dlwait N: until N downloads ended (at most 60 s)
				k, _ := strconv.Atoi(f[1])
				t.pump(60*time.Second, func() bool { return len(t.dlDone) >= k })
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
			step["title"] = t.title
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
	res["downloads"] = t.dlDone
	var lm, fm [][]any
	for _, l := range t.links {
		lm = append(lm, []any{l.x, l.y, l.w, l.h, l.url})
	}
	for _, f := range t.fields {
		fm = append(fm, []any{f.id, f.x, f.y, f.w, f.h, f.kind})
	}
	res["linkmap"], res["fieldmap"] = lm, fm
	res["asks"] = t.asks
	res["sound"] = t.sound
	res["sound_why"] = t.soundW
	res["sound_pieces"] = t.pieces
	res["tone_hz"] = t.toneHz()
	res["sealed"] = t.seal
	res["scale"] = t.scale
	if n := len(t.frameAt) - at0; n > 1 { // (the pictures' pace while the page moves, after the first view)
		res["frames_per_s"] = float64(n-1) * 1000 / float64(t.frameAt[len(t.frameAt)-1]-t.frameAt[at0]+1)
		res["frames_after_first"] = t.frames - f0
	}
	if out != "" && t.pic != nil {
		if err := t.writePNG(out); err != nil {
			return fail("%s: %v", out, err)
		}
	}
	cmp := t.pic
	if t.scale > 1 && cmp != nil { // (the server's pictures are 1/scale: compare its pixels)
		sc := t.scale
		cmp = newPicture(t.pic.w/sc, t.pic.h/sc)
		for y := 0; y < cmp.h; y++ {
			for x := 0; x < cmp.w; x++ {
				cmp.px[y*cmp.w+x] = t.pic.px[y*sc*t.pic.w+x*sc]
			}
		}
	}
	if ref != "" && cmp != nil {
		bad, tiles, err := comparePNG(cmp, ref, 48)
		if err != nil {
			return fail("%s: %v", ref, err)
		}
		res["ref_bad"] = bad     // pixels more than a palette's rounding away from Firefox's
		res["ref_tiles"] = tiles // tiles holding them
		if exact, _, err := comparePNG(cmp, ref, 2); err == nil {
			res["ref_off2"] = exact // (D124) pixels more than 2 levels off: a page without photos has none
		}
		sh := strings.TrimSuffix(ref, "-last.png") + "-shown.png"
		if t.lastFrame > 0 { // (the frame this client drew last: a moving page's newest may be on its way)
			sh = strings.TrimSuffix(ref, "-last.png") + fmt.Sprintf("-frame%d-shown.png", t.lastFrame)
		}
		if sh != ref {
			if bad, tiles, err := comparePNG(cmp, sh, 0); err == nil {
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
