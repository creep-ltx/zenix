// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: one Amiga's session (docs/d119-remote-render.md sections 4 and 5): its tabs in Firefox, the
// pictures (one frame in flight, the next after C_ACK), the maps, and the input sent back to the page.
package main

import (
	"bufio"
	"bytes"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"image"
	"image/png"
	"log"
	"math"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"
)

type clientHello struct {
	cnonce    []byte // the viewer's 16 random bytes (protocol 2): the seal's keys hang on them too
	w, h      int
	mode      int
	pens      []uint32
	maxmsg    int
	zoom      int
	rate      int
	opts      int
	lang      string
	name      string
	maxColour int
	codings   int // C_HELLO's flags: 1 runs, 2 LZ4
	flags     int // C_HELLO's flags whole (D124: cfD124, cfSealPriv, cfSealAll)
	scale     int // (D124) C_HELLO's trailing scale, 1-4
}

type session struct {
	id     uint32
	srv    *server
	ff     *bidi
	conn   net.Conn
	out    *bufio.Writer
	hello  clientHello
	enc    *encoder
	tabs   []string // browsing contexts, in order
	cur    int
	userCx string // the cookie jar (-private), "" the default
	w, h   int
	zoom   int

	in       chan clientMsg
	events   chan bidiEvent
	frameID  uint32
	inflight bool
	pending  bool
	loading  bool
	burst    []time.Time
	nextShot time.Time
	interval time.Duration
	lastChg  time.Time
	lastSY   float64
	lastSX   float64
	haveSY   bool
	lastLink []byte
	lastFld  []byte
	lastSt   []byte
	lastTabs []byte
	fieldIDs map[int]bool
	done     chan struct{}
	verbose  bool
	mu       sync.Mutex

	// D124 (docs/d124-remote-full.md)
	d124     bool       // the client knows D124's messages
	seal     int        // swSealPriv, swSealAll or 0
	sealOut  *sealer    // what this server sends (K_s)
	sealIn   *sealer    // what the client sends (K_c)
	wmu      sync.Mutex // the writer: the session's goroutine, the downloads' and the sound's
	scale    int        // the picture at 1/scale of the view
	born     time.Time  // the session's clock (S_FRAME's and S_AUDIO's times)
	dls      map[uint32]*download
	dlNext   uint32
	ups      *upload
	asks     map[uint32]fileAsk
	askNext  uint32
	snd      *soundRec
	keysDown map[string]bool
}

type clientMsg struct {
	t   byte
	p   []byte
	err error
}

func (s *session) logf(f string, a ...any) {
	if s.verbose {
		log.Printf("session %d: %s", s.id, fmt.Sprintf(f, a...))
	}
}

// send writes one message (sealed when the session's level says so); any goroutine may call it
func (s *session) send(b []byte) error {
	s.wmu.Lock()
	defer s.wmu.Unlock()
	if s.sealOut != nil && sealedType(s.seal, b[4]) {
		b = s.sealOut.seal(b)
	}
	s.conn.SetWriteDeadline(time.Now().Add(60 * time.Second))
	_, err := s.out.Write(b)
	return err
}

func (s *session) flush() error {
	s.wmu.Lock()
	defer s.wmu.Unlock()
	return s.out.Flush()
}

// ms: the session's clock (S_FRAME's and S_AUDIO's times)
func (s *session) ms() uint32 { return uint32(time.Since(s.born) / time.Millisecond) }

// pw, ph: the picture's size (the view's at 1/scale)
func (s *session) pw() int { return max(1, s.w/s.scale) }
func (s *session) ph() int { return max(1, s.h/s.scale) }

func (s *session) z() float64 { return float64(s.zoom) / 100 }

func (s *session) ctx() string {
	if s.cur < 0 || s.cur >= len(s.tabs) {
		return ""
	}
	return s.tabs[s.cur]
}

func (s *session) setViewport(ctx string) error {
	z := s.z()
	_, err := s.ff.call("browsingContext.setViewport", map[string]any{
		"context":          ctx,
		"viewport":         map[string]any{"width": int(math.Round(float64(s.w) / z)), "height": int(math.Round(float64(s.h) / z))},
		"devicePixelRatio": z / float64(s.scale),
	})
	return err
}

func (s *session) newTab(url string) error {
	p := map[string]any{"type": "tab"}
	if s.userCx != "" {
		p["userContext"] = s.userCx
	}
	var c struct{ Context string }
	for try := 0; ; try++ {
		r, err := s.ff.call("browsingContext.create", p)
		if err == nil {
			json.Unmarshal(r, &c)
			if err = s.setViewport(c.Context); err == nil {
				break
			}
		}
		if try == 4 || !strings.Contains(err.Error(), "no such frame") {
			return err
		}
		// (a tab made while another session's tab is closing (Firefox makes it beside the closing one) can fail or be
		// discarded with it: made again, a moment later)
		s.logf("the new tab failed (%v): made again", err)
		time.Sleep(100 * time.Millisecond)
	}
	s.mu.Lock()
	s.tabs = append(s.tabs, c.Context)
	s.cur = len(s.tabs) - 1
	s.mu.Unlock()
	s.srv.own(c.Context, s)
	s.enc.reset()
	s.haveSY = false
	if url != "" {
		return s.navigate(url)
	}
	return nil
}

// allowedURL: only http: and https: are opened (section 8)
func allowedURL(u string) bool {
	l := strings.ToLower(strings.TrimSpace(u))
	return strings.HasPrefix(l, "http://") || strings.HasPrefix(l, "https://") || l == "about:blank"
}

func (s *session) navigate(url string) error {
	if !allowedURL(url) {
		s.sendError(1, "Only http: and https: addresses are opened by the render server")
		return nil
	}
	s.loading = true
	s.kick()
	_, err := s.ff.call("browsingContext.navigate", map[string]any{"context": s.ctx(), "url": url, "wait": "none"})
	if err != nil {
		s.sendError(2, "The page could not be opened: "+err.Error())
	}
	return nil
}

func (s *session) sendError(code int, text string) {
	m := newMsg(S_ERROR)
	m.u8(code)
	m.text(text)
	s.send(m.done())
	s.flush()
}

// kick: captures soon after something happened (input, an event): 30, 120, 300, 800 and 1600 ms later
func (s *session) kick() {
	now := time.Now()
	s.burst = s.burst[:0]
	for _, d := range []int{30, 120, 300, 800, 1600} {
		s.burst = append(s.burst, now.Add(time.Duration(d)*time.Millisecond))
	}
	s.lastChg = now
}

func (s *session) due() time.Time {
	var t time.Time
	if len(s.burst) > 0 {
		t = s.burst[0]
	}
	if !s.nextShot.IsZero() && (t.IsZero() || s.nextShot.Before(t)) {
		t = s.nextShot
	}
	return t
}

func (s *session) run() {
	defer s.end()
	if err := s.newTab(""); err != nil {
		s.logf("the first tab: %v", err)
		s.sendError(5, "The render server's Firefox failed: "+err.Error())
		return
	}
	s.sendTabs()
	timer := time.NewTimer(time.Hour)
	for {
		d := s.due()
		wait := time.Hour
		if !d.IsZero() {
			wait = time.Until(d)
			if wait < 0 {
				wait = 0
			}
		}
		timer.Reset(wait)
		select {
		case m := <-s.in:
			timer.Stop()
			if m.err != nil {
				s.logf("the client: %v", m.err)
				return
			}
			t, p := m.t, m.p
			if t&sealedBit != 0 {
				if s.sealIn == nil {
					s.logf("a sealed message in an unsealed session")
					return
				}
				var err error
				if p, err = s.sealIn.open(t, p); err != nil {
					log.Printf("session %d: %v: the connection is closed", s.id, err)
					return
				}
				t &^= sealedBit
			} else if s.sealIn != nil && sealedType(s.seal, t) {
				log.Printf("session %d: an unsealed message (type %d) in a sealed session: the connection is closed", s.id, t)
				return
			}
			if !s.handle(t, p) {
				return
			}
		case ev := <-s.events:
			timer.Stop()
			s.event(ev)
		case <-timer.C:
			now := time.Now()
			for len(s.burst) > 0 && !s.burst[0].After(now) {
				s.burst = s.burst[1:]
			}
			if !s.nextShot.IsZero() && !s.nextShot.After(now) {
				s.nextShot = time.Time{}
			}
			if s.inflight {
				s.pending = true
				continue
			}
			s.capture()
		}
	}
}

func (s *session) end() {
	close(s.done)
	s.d124End()
	s.srv.drop(s)
	for _, c := range s.tabs {
		s.ff.callTimeout("browsingContext.close", map[string]any{"context": c}, 5*time.Second)
	}
	if s.userCx != "" {
		s.ff.callTimeout("browser.removeUserContext", map[string]any{"userContext": s.userCx}, 5*time.Second)
	}
	s.conn.Close()
}

// handle one client message -> false: the session ends
func (s *session) handle(t byte, p []byte) bool {
	r := &msgReader{b: p}
	z := s.z()
	switch t {
	case C_PING:
		id := r.u32()
		m := newMsg(S_PONG)
		m.u32(id)
		n, max := s.srv.load()
		m.u8(n)
		m.u8(max)
		s.send(m.done())
		s.flush()
	case C_OPEN:
		u := r.text()
		if r.err() != nil {
			return false
		}
		s.logf("open %s", u)
		s.navigate(u)
	case C_NAV:
		op := r.u8()
		ctx := s.ctx()
		switch op {
		case 1:
			s.ff.call("browsingContext.traverseHistory", map[string]any{"context": ctx, "delta": -1})
		case 2:
			s.ff.call("browsingContext.traverseHistory", map[string]any{"context": ctx, "delta": 1})
		case 3:
			s.loading = true
			s.ff.call("browsingContext.reload", map[string]any{"context": ctx, "wait": "none"})
		case 4:
			s.callJS(jsStop)
			s.loading = false
		}
		s.kick()
	case C_SIZE:
		w, h := r.u16(), r.u16()
		if r.err() != nil || w < 16 || h < 16 || w > 4096 || h > 4096 {
			return false
		}
		s.w, s.h = w, h
		s.setViewport(s.ctx())
		s.enc.reset()
		s.haveSY = false
		s.kick()
	case C_ZOOM:
		zm := r.u16()
		if zm < 30 || zm > 300 {
			return false
		}
		s.zoom = zm
		s.setViewport(s.ctx())
		s.enc.reset()
		s.haveSY = false
		s.kick()
	case C_POINTER:
		kind, btn, q, x, y := r.u8(), r.u8(), r.u16(), r.s16(), r.s16()
		if r.err() != nil || btn > 2 {
			return false
		}
		a := []any{map[string]any{"type": "pointerMove", "x": cssCoord(x, z, s.w), "y": cssCoord(y, z, s.h)}}
		switch kind {
		case 2:
			a = append(a, map[string]any{"type": "pointerDown", "button": btn})
		case 3:
			a = append(a, map[string]any{"type": "pointerUp", "button": btn})
		}
		s.actions(q, map[string]any{"type": "pointer", "id": "mouse", "parameters": map[string]any{"pointerType": "mouse"}, "actions": a})
		if kind != 1 {
			s.kick()
		} else if len(s.burst) == 0 {
			s.burst = append(s.burst, time.Now().Add(150*time.Millisecond)) // a hover may change the page
		}
	case C_SCROLL:
		x, y, dx, dy := r.s16(), r.s16(), r.s16(), r.s16()
		if r.err() != nil {
			return false
		}
		s.actions(0, map[string]any{"type": "wheel", "id": "wheel", "actions": []any{map[string]any{
			"type": "scroll", "x": cssCoord(x, z, s.w), "y": cssCoord(y, z, s.h),
			"deltaX": int(math.Round(float64(dx) / z)), "deltaY": int(math.Round(float64(dy) / z))}}})
		s.kick()
	case C_KEY:
		k, q := r.u32(), r.u16()
		if r.err() != nil {
			return false
		}
		v := keyValue(k)
		if v == "" {
			return true
		}
		s.actions(q, map[string]any{"type": "key", "id": "keys", "actions": []any{
			map[string]any{"type": "keyDown", "value": v}, map[string]any{"type": "keyUp", "value": v}}})
		s.kick()
	case C_TEXT:
		txt := r.text()
		if r.err() != nil {
			return false
		}
		var a []any
		for _, c := range txt {
			a = append(a, map[string]any{"type": "keyDown", "value": string(c)}, map[string]any{"type": "keyUp", "value": string(c)})
		}
		if len(a) > 0 {
			s.actions(0, map[string]any{"type": "key", "id": "keys", "actions": a})
		}
		s.kick()
	case C_FIELD:
		id, fl, v := r.u16(), r.u8(), r.text()
		if r.err() != nil {
			return false
		}
		s.callJS(jsSetField, map[string]any{"type": "number", "value": id}, map[string]any{"type": "string", "value": v},
			map[string]any{"type": "boolean", "value": fl&1 != 0})
		if fl&1 != 0 {
			s.actions(0, map[string]any{"type": "key", "id": "keys", "actions": []any{
				map[string]any{"type": "keyDown", "value": ""}, map[string]any{"type": "keyUp", "value": ""}}})
		}
		s.kick()
	case C_ACK:
		id := r.u32()
		if id == s.frameID {
			s.inflight = false
			if s.pending { // (an animation: the capture that came due while the frame was in flight, at once)
				s.pending = false
				s.capture()
			}
		}
	case C_DIALOG:
		acc, txt := r.u8(), r.text()
		p := map[string]any{"context": s.ctx(), "accept": acc == 1}
		if acc == 1 && txt != "" {
			p["userText"] = txt
		}
		s.ff.call("browsingContext.handleUserPrompt", p)
		s.kick()
	case C_REFRESH:
		x, y, w, h := r.s16(), r.s16(), r.u16(), r.u16()
		if r.err() != nil {
			return false
		}
		sc := s.scale
		s.enc.refresh(rect{x / sc, y / sc, (x%sc + w + sc - 1) / sc, (y%sc + h + sc - 1) / sc})
		s.kick()
	case C_TAB:
		op := r.u8()
		switch op {
		case 1:
			u := r.text()
			if len(s.tabs) >= 16 {
				s.sendError(3, "16 tabs at most")
				break
			}
			s.newTab(u)
		case 2:
			i := r.u8()
			if i < len(s.tabs) {
				s.cur = i
				s.setViewport(s.ctx())
				s.ff.call("browsingContext.activate", map[string]any{"context": s.ctx()})
				s.enc.reset()
				s.haveSY = false
			}
		case 3:
			i := r.u8()
			if i < len(s.tabs) && len(s.tabs) > 1 {
				c := s.tabs[i]
				s.removeTab(c)
				s.ff.call("browsingContext.close", map[string]any{"context": c})
			}
		}
		s.sendTabs()
		s.kick()
	case C_BYE:
		return false
	case C_HELLO:
		return false
	default:
		if t >= C_KEYEV && t <= C_SCALE && s.d124 {
			return s.handleD124(t, r)
		}
		// unknown types are skipped (later versions add types)
	}
	return true
}

func (s *session) removeTab(c string) {
	for i, t := range s.tabs {
		if t == c {
			s.tabs = append(s.tabs[:i], s.tabs[i+1:]...)
			if s.cur >= i && s.cur > 0 {
				s.cur--
			}
			s.srv.disown(c)
			s.enc.reset()
			s.haveSY = false
			return
		}
	}
}

func cssCoord(v int, z float64, lim int) int {
	if v < 0 {
		v = 0
	}
	if v >= lim {
		v = lim - 1
	}
	return int(float64(v) / z)
}

// keyValue: C_KEY's code as WebDriver's key value
func keyValue(k uint32) string {
	if k < keySpecial {
		if k < 32 || (k >= 0xD800 && k < 0xE000) {
			return ""
		}
		return string(rune(k))
	}
	sp := map[uint32]string{1: "", 2: "", 3: "", 4: "", 5: "", 6: "", 7: "",
		8: "", 9: "", 10: "", 11: "", 12: "", 13: "", 14: ""}
	n := k - keySpecial
	if v, ok := sp[n]; ok {
		return v
	}
	if n >= 15 && n <= 26 {
		return string(rune(0xE031 + n - 15))
	}
	return ""
}

// actions sends input with the qualifiers held around it
func (s *session) actions(q int, src map[string]any) {
	list := []any{}
	var mods []string
	for _, m := range []struct {
		bit int
		key string
	}{{1, ""}, {2, ""}, {4, ""}, {8, ""}} {
		if q&m.bit != 0 {
			mods = append(mods, m.key)
		}
	}
	if len(mods) > 0 {
		var down, up []any
		for _, k := range mods {
			down = append(down, map[string]any{"type": "keyDown", "value": k})
			up = append(up, map[string]any{"type": "keyUp", "value": k})
		}
		if src["type"] == "key" {
			acts := append(append(down, src["actions"].([]any)...), up...)
			src["actions"] = acts
			list = append(list, src)
		} else {
			list = append(list, map[string]any{"type": "key", "id": "mods", "actions": down}, src)
			defer s.ff.call("input.performActions", map[string]any{"context": s.ctx(), "actions": []any{
				map[string]any{"type": "key", "id": "mods", "actions": up}}})
		}
	} else {
		list = append(list, src)
	}
	if _, err := s.ff.call("input.performActions", map[string]any{"context": s.ctx(), "actions": list}); err != nil {
		s.logf("input: %v", err)
	}
}

func (s *session) callJS(fn string, args ...any) (string, error) {
	p := map[string]any{"functionDeclaration": fn, "awaitPromise": false, "target": map[string]any{"context": s.ctx()},
		"resultOwnership": "none"}
	if len(args) > 0 {
		p["arguments"] = args
	}
	r, err := s.ff.call("script.callFunction", p)
	if err != nil {
		return "", err
	}
	var res struct {
		Type   string
		Result struct {
			Type  string
			Value any
		}
		ExceptionDetails struct{ Text string }
	}
	json.Unmarshal(r, &res)
	if res.Type == "exception" {
		return "", fmt.Errorf("the page's script: %s", res.ExceptionDetails.Text)
	}
	if v, ok := res.Result.Value.(string); ok {
		return v, nil
	}
	return "", nil
}

func (s *session) event(ev bidiEvent) {
	var p struct {
		Context        string
		URL            string
		Type           string
		Message        string
		DefaultValue   string
		OriginalOpener string
		Parent         *string
	}
	json.Unmarshal(ev.Params, &p)
	switch ev.Method {
	case "browsingContext.navigationStarted":
		if p.Context == s.ctx() {
			s.loading = true
			s.haveSY = false
			s.kick()
		}
	case "browsingContext.domContentLoaded", "browsingContext.fragmentNavigated", "browsingContext.historyUpdated":
		if p.Context == s.ctx() {
			s.kick()
		}
	case "browsingContext.load":
		if p.Context == s.ctx() {
			s.loading = false
			s.kick()
		}
	case "browsingContext.userPromptOpened":
		if p.Context == s.ctx() {
			k := map[string]int{"alert": 1, "confirm": 2, "prompt": 3, "beforeunload": 4}[p.Type]
			if k == 0 {
				k = 1
			}
			m := newMsg(S_DIALOG)
			m.u8(k)
			m.text(p.Message)
			m.text(p.DefaultValue)
			s.send(m.done())
			s.flush()
		}
	case "browsingContext.contextCreated":
		// a pop-up of one of this session's tabs: a new tab, shown (as Firefox opens one)
		if p.Parent == nil && p.OriginalOpener != "" && s.owns(p.OriginalOpener) && len(s.tabs) < 16 {
			s.tabs = append(s.tabs, p.Context)
			s.cur = len(s.tabs) - 1
			s.srv.own(p.Context, s)
			s.setViewport(p.Context)
			s.enc.reset()
			s.haveSY = false
			s.sendTabs()
			s.kick()
		}
	case "browsingContext.contextDestroyed":
		if s.owns(p.Context) {
			s.removeTab(p.Context)
			if len(s.tabs) == 0 {
				s.newTab("about:blank")
			}
			s.sendTabs()
			s.kick()
		}
	case "browsingContext.downloadWillBegin", "browsingContext.downloadEnd", "input.fileDialogOpened":
		if s.owns(p.Context) {
			s.eventD124(ev)
		}
	}
}

func (s *session) owns(c string) bool {
	for _, t := range s.tabs {
		if t == c {
			return true
		}
	}
	return false
}

func (s *session) sendTabs() {
	m := newMsg(S_TABS)
	m.u8(len(s.tabs))
	m.u8(s.cur)
	for range s.tabs {
		m.text("")
	}
	b := m.done()
	if !bytes.Equal(b, s.lastTabs) {
		s.lastTabs = b
		s.send(b)
		s.flush()
	}
}

// capture: the view's picture and the page's state; a frame when anything changed
func (s *session) capture() {
	ctx := s.ctx()
	if ctx == "" {
		return
	}
	t0 := time.Now()
	stTxt, err := s.callJS(jsState, map[string]any{"type": "number", "value": 512}, map[string]any{"type": "number", "value": 64})
	var st pageState
	if err == nil {
		json.Unmarshal([]byte(stTxt), &st)
	}
	r, err := s.ff.call("browsingContext.captureScreenshot", map[string]any{"context": ctx, "origin": "viewport",
		"format": map[string]any{"type": "image/png"}})
	if err != nil {
		s.logf("capture: %v", err)
		s.nextShot = time.Now().Add(500 * time.Millisecond)
		return
	}
	var shot struct{ Data string }
	json.Unmarshal(r, &shot)
	raw, err := base64.StdEncoding.DecodeString(shot.Data)
	if err != nil {
		return
	}
	img, err := png.Decode(bytes.NewReader(raw))
	if err != nil {
		s.logf("capture: %v", err)
		return
	}
	t1 := time.Now()
	pic := toPicture(img, s.pw(), s.ph())
	if d := os.Getenv("ZWR_DUMP"); d != "" { // (tests: Firefox's own last picture, to compare the client's with)
		f := filepath.Join(d, fmt.Sprintf("session%d-last.png", s.id)) // (whole or not at all: a client reads it meanwhile)
		if os.WriteFile(f+".new", raw, 0o600) == nil {
			os.Rename(f+".new", f)
		}
	}
	z := s.z()
	zs := z / float64(s.scale) // (the picture's pixels)
	if drawCaret(pic, st.Caret, zs) {
		if d := os.Getenv("ZWR_DUMP"); d != "" { // (the tests' reference has it too)
			writePNG(filepath.Join(d, fmt.Sprintf("session%d-last.png", s.id)), pic)
		}
	}
	dy := 0
	if s.haveSY {
		dy = int(math.Round(st.SY*zs)) - int(math.Round(s.lastSY*zs))
	}
	dx := 0
	if s.haveSY {
		dx = int(math.Round(st.SX*zs)) - int(math.Round(s.lastSX*zs))
	}
	s.lastSY, s.lastSX, s.haveSY = st.SY, st.SX, err == nil
	before := s.enc.stats.bytes
	msgs := s.enc.frame(pic, dx, dy)
	changed := len(msgs) > 0
	if changed {
		s.frameID++
		m := newMsg(S_FRAME)
		m.u32(s.frameID)
		m.u16(s.w)
		m.u16(s.h)
		m.u32(uint32(st.SX * z))
		m.u32(uint32(st.SY * z))
		m.u32(uint32(st.PW * z))
		m.u32(uint32(st.PH * z))
		if s.d124 { // (D124: the capture's time and the scale)
			m.u32(uint32(t0.Sub(s.born) / time.Millisecond))
			m.u8(s.scale)
		}
		s.send(m.done())
		for _, b := range msgs {
			if b[4] == S_COPY {
				s.enc.stats.bytes += len(b)
			}
			s.send(b)
		}
		e := newMsg(S_END)
		e.u32(s.frameID)
		s.send(e.done())
		s.inflight = true
		if d := os.Getenv("ZWR_DUMP"); d != "" && s.enc.shown != nil { // (tests: what the client should show now)
			writePNG(filepath.Join(d, fmt.Sprintf("session%d-shown.png", s.id)), s.enc.shown)
			writePNG(filepath.Join(d, fmt.Sprintf("session%d-frame%d-shown.png", s.id, s.frameID)), s.enc.shown)
		}
		s.lastChg = time.Now()
	}
	s.sendMaps(&st, pic, z)
	s.flush()
	if changed {
		s.logf("frame %d: %d messages, %d bytes, capture %v, coding %v", s.frameID, len(msgs), s.enc.stats.bytes-before,
			t1.Sub(t0).Round(time.Millisecond), time.Since(t1).Round(time.Millisecond))
	}
	// the next look: while it moves at the client's rate, then slower, none after 30 s of stillness
	now := time.Now()
	rate := s.hello.rate
	switch {
	case s.loading:
		s.nextShot = now.Add(250 * time.Millisecond)
	case changed && rate > 0:
		s.interval = time.Second / time.Duration(rate)
		s.nextShot = now.Add(s.interval)
	case rate > 0 && now.Sub(s.lastChg) < 30*time.Second:
		if s.interval == 0 {
			s.interval = time.Second / time.Duration(rate)
		}
		s.interval *= 2
		if s.interval > 2*time.Second {
			s.interval = 2 * time.Second
		}
		s.nextShot = now.Add(s.interval)
	default:
		s.nextShot = time.Time{}
	}
}

func toPicture(img image.Image, w, h int) *picture {
	p := newPicture(w, h)
	b := img.Bounds()
	for i := range p.px {
		p.px[i] = 0xFFFFFF
	}
	switch m := img.(type) {
	case *image.NRGBA:
		for y := 0; y < h && y < b.Dy(); y++ {
			row := m.Pix[y*m.Stride:]
			for x := 0; x < w && x < b.Dx(); x++ {
				o := x * 4
				p.px[y*w+x] = uint32(row[o])<<16 | uint32(row[o+1])<<8 | uint32(row[o+2])
			}
		}
	case *image.RGBA:
		for y := 0; y < h && y < b.Dy(); y++ {
			row := m.Pix[y*m.Stride:]
			for x := 0; x < w && x < b.Dx(); x++ {
				o := x * 4
				p.px[y*w+x] = uint32(row[o])<<16 | uint32(row[o+1])<<8 | uint32(row[o+2])
			}
		}
	default:
		for y := 0; y < h && y < b.Dy(); y++ {
			for x := 0; x < w && x < b.Dx(); x++ {
				r, g, bl, _ := img.At(b.Min.X+x, b.Min.Y+y).RGBA()
				p.px[y*w+x] = (r>>8)<<16 | (g>>8)<<8 | bl>>8
			}
		}
	}
	return p
}

// parseColour reads CSS's rgb()/rgba() -> colour, opaque
func parseColour(s string) (uint32, bool) {
	s = strings.TrimSpace(s)
	i, j := strings.IndexByte(s, '('), strings.IndexByte(s, ')')
	if i < 0 || j < i {
		return 0, false
	}
	parts := strings.FieldsFunc(s[i+1:j], func(r rune) bool { return r == ',' || r == ' ' || r == '/' })
	if len(parts) < 3 {
		return 0, false
	}
	var v [3]uint32
	for k := 0; k < 3; k++ {
		f, err := strconv.ParseFloat(parts[k], 64)
		if err != nil {
			return 0, false
		}
		v[k] = uint32(math.Max(0, math.Min(255, f)))
	}
	if len(parts) >= 4 {
		if a, err := strconv.ParseFloat(strings.TrimSuffix(parts[3], "%"), 64); err == nil && a < 0.5 {
			return 0, false
		}
	}
	return v[0]<<16 | v[1]<<8 | v[2], true
}

func (s *session) sendMaps(st *pageState, pic *picture, z float64) {
	sc := func(v float64) int { return int(math.Round(v * z)) }
	if s.hello.opts&optLinks != 0 {
		m := newMsg(S_LINKS)
		n := 0
		var body msgWriter
		for _, l := range st.Links {
			if len(l) != 5 {
				continue
			}
			x, _ := l[0].(float64)
			y, _ := l[1].(float64)
			w, _ := l[2].(float64)
			h, _ := l[3].(float64)
			u, _ := l[4].(string)
			if len(body.b)+len(u) > s.hello.maxmsg-64 {
				break
			}
			body.s16(sc(x))
			body.s16(sc(y))
			body.u16(max(1, sc(w)))
			body.u16(max(1, sc(h)))
			body.text(u)
			n++
		}
		m.u16(n)
		m.bytes(body.b)
		b := m.done()
		if !bytes.Equal(b, s.lastLink) {
			s.lastLink = b
			s.send(b)
		}
	}
	if s.hello.opts&optFields != 0 {
		m := newMsg(S_FIELDS)
		var body msgWriter
		n := 0
		for _, f := range st.Fields {
			fg, ok := parseColour(f.FG)
			if !ok {
				fg = 0
			}
			bg, ok := parseColour(f.BG)
			if !ok {
				x, y := (sc(f.X)+2)/s.scale, (sc(f.Y)+2)/s.scale
				bg = 0xFFFFFF
				if x >= 0 && y >= 0 && x < pic.w && y < pic.h {
					bg = pic.px[y*pic.w+x]
				}
			}
			if len(body.b)+len(f.V) > s.hello.maxmsg-64 {
				break
			}
			body.u16(f.ID)
			body.s16(sc(f.X))
			body.s16(sc(f.Y))
			body.u16(max(1, sc(f.W)))
			body.u16(max(1, sc(f.H)))
			body.u8(f.K)
			fl := 0
			if f.F {
				fl |= 1
			}
			if f.RO {
				fl |= 2
			}
			body.u8(fl)
			body.u16(min(f.Max, 65535))
			body.u8(min(255, sc(f.FS)))
			body.u8(int(fg >> 16 & 255))
			body.u8(int(fg >> 8 & 255))
			body.u8(int(fg & 255))
			body.u8(int(bg >> 16 & 255))
			body.u8(int(bg >> 8 & 255))
			body.u8(int(bg & 255))
			body.text(f.V)
			n++
		}
		m.u16(n)
		m.bytes(body.b)
		b := m.done()
		if !bytes.Equal(b, s.lastFld) {
			s.lastFld = b
			s.send(b)
		}
	}
	m := newMsg(S_STATE)
	fl := 0
	if s.loading {
		fl |= 1
	}
	if st.Back {
		fl |= 2
	}
	if st.Fwd {
		fl |= 4
	}
	if strings.HasPrefix(st.URL, "https:") {
		fl |= 8
	}
	m.u8(fl)
	m.text(st.URL)
	m.text(st.Title)
	b := m.done()
	if !bytes.Equal(b, s.lastSt) {
		s.lastSt = b
		s.send(b)
		s.logf("state: %q %q loading=%v", st.URL, st.Title, s.loading)
	}
}

// writePNG writes a picture (tests and -client)
// the text cursor drawn into the view's picture (jsCaret): two pixels wide at 100 % and up, one below
func drawCaret(p *picture, c []any, z float64) bool {
	if len(c) < 4 {
		return false
	}
	x, ok1 := c[0].(float64)
	y, ok2 := c[1].(float64)
	h, ok3 := c[2].(float64)
	col, ok4 := c[3].(string)
	if !ok1 || !ok2 || !ok3 || !ok4 || h <= 0 || h > 1000 {
		return false
	}
	rgb, _ := parseColour(col)
	w := 1
	if z >= 1 {
		w = 2
	}
	x0, y0, y1 := int(math.Round(x*z)), int(math.Round(y*z)), int(math.Round((y+h)*z))
	for py := max(y0, 0); py < min(y1, p.h); py++ {
		for px := max(x0, 0); px < min(x0+w, p.w); px++ {
			p.px[py*p.w+px] = rgb
		}
	}
	return x0+w > 0 && x0 < p.w && y1 > 0 && y0 < p.h
}

func writePNG(path string, p *picture) error {
	img := image.NewNRGBA(image.Rect(0, 0, p.w, p.h))
	for i, c := range p.px {
		o := i * 4
		img.Pix[o], img.Pix[o+1], img.Pix[o+2], img.Pix[o+3] = uint8(c>>16), uint8(c>>8), uint8(c), 255
	}
	f, err := os.Create(path + ".new")
	if err != nil {
		return err
	}
	err = png.Encode(f, img)
	if e := f.Close(); err == nil {
		err = e
	}
	if err != nil {
		return err
	}
	return os.Rename(path+".new", path)
}
