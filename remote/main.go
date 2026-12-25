// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: the render server for Zenith Web's external rendering (DESIGN D119, docs/d119-remote-render.md;
// docs/man/zenith-render.txt). A headless Firefox draws the pages; the Amiga's viewer (zenith-web-remote) gets the
// changed parts of the picture and sends the input back over one TCP connection (protocol version 1, section 5).
//
//	zenith-render [-listen ADDR:PORT] [-token-file FILE] [-firefox PATH] [-data DIR] [-sessions N] [-private] [-v]
//	zenith-render -show-token | -version
//	zenith-render -ping HOST[:PORT]
//	zenith-render -client HOST[:PORT] [-token-file FILE] [-o FILE.png] [-size WxH] URL
package main

import (
	"bufio"
	"crypto/hmac"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"log"
	"net"
	"os"
	"os/signal"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"syscall"
	"time"
)

const version = "0.1b3"

type server struct {
	token    string
	ffPath   string
	data     string
	maxSess  int
	private  bool
	verbose  bool
	mu       sync.Mutex
	ff       *bidi
	ffIdle   *time.Timer
	sessions map[uint32]*session
	owners   map[string]*session // browsing context -> its session
	nextID   uint32
	fails    map[string][]time.Time
	sound    *soundSys // (D124) the page's sound
}

func dataDir(opt string) string {
	if opt != "" {
		return opt
	}
	if d := os.Getenv("ZENITH_RENDER_DATA"); d != "" {
		return d
	}
	switch runtime.GOOS {
	case "windows":
		if d := os.Getenv("LOCALAPPDATA"); d != "" {
			return filepath.Join(d, "zenith-render")
		}
	case "darwin":
		if h, err := os.UserHomeDir(); err == nil {
			return filepath.Join(h, "Library", "Application Support", "zenith-render")
		}
	}
	if d := os.Getenv("XDG_DATA_HOME"); d != "" {
		return filepath.Join(d, "zenith-render")
	}
	if h, err := os.UserHomeDir(); err == nil {
		return filepath.Join(h, ".local", "share", "zenith-render")
	}
	return "zenith-render-data"
}

// loadToken: the environment, the file, or a new one written to the file (mode 600) -> token, made
func loadToken(file string, make bool) (string, bool, error) {
	if t := strings.TrimSpace(os.Getenv("ZENITH_RENDER_TOKEN")); t != "" {
		return t, false, nil
	}
	b, err := os.ReadFile(file)
	if err == nil {
		t := strings.TrimSpace(string(b))
		if t == "" {
			return "", false, fmt.Errorf("%s: empty", file)
		}
		return t, false, nil
	}
	if !errors.Is(err, os.ErrNotExist) || !make {
		return "", false, err
	}
	var r [18]byte
	if _, err := rand.Read(r[:]); err != nil {
		return "", false, err
	}
	t := hex.EncodeToString(r[:])
	if err := os.MkdirAll(filepath.Dir(file), 0o700); err != nil {
		return "", false, err
	}
	if err := os.WriteFile(file, []byte(t+"\n"), 0o600); err != nil {
		return "", false, err
	}
	return t, true, nil
}

func main() {
	listen := flag.String("listen", fmt.Sprintf("0.0.0.0:%d", defaultPort), "the address and port to listen on")
	tokenFile := flag.String("token-file", "", "the token's file (default DATA/token; ZENITH_RENDER_TOKEN wins)")
	ffPath := flag.String("firefox", "", "Firefox's program (default: found on PATH or in the usual places)")
	data := flag.String("data", "", "the folder for Firefox's profile and the token")
	sessions := flag.Int("sessions", 4, "Amigas served at once")
	private := flag.Bool("private", false, "every session its own cookies, gone when it ends")
	verbose := flag.Bool("v", false, "say what happens")
	showToken := flag.Bool("show-token", false, "print the token (made if there is none) and end")
	showVersion := flag.Bool("version", false, "print the version and end")
	ping := flag.String("ping", "", "measure the round trip to a server and end")
	client := flag.String("client", "", "the test client: connect to HOST[:PORT], open the URL, write the picture")
	outPNG := flag.String("o", "", "(-client) the picture's file")
	size := flag.String("size", "640x400", "(-client) the view's size")
	script := flag.String("script", "", "(-client) the steps after the page: click X Y, type ID TEXT, scroll DY, wait MS, key NAME")
	pens := flag.Int("pens", 0, "(-client) pretend a chip screen of this many pens (mode 1)")
	jsonOut := flag.Bool("json", false, "(-client) the figures as JSON on the output")
	ref := flag.String("ref", "", "(-client) compare the picture at the end with this PNG (the server's ZWR_DUMP)")
	soundMode := flag.String("sound", "auto", "the page's sound for the Amigas: auto (a PulseAudio null sink) or off")
	var co clientOpts
	flag.StringVar(&co.seal, "seal", "", "(-client) seal the link: private or all")
	flag.IntVar(&co.scale, "scale", 1, "(-client) the picture at 1/scale of the view")
	flag.StringVar(&co.download, "save", "", "(-client) the folder downloads are written to")
	flag.StringVar(&co.upload, "upload", "", "(-client) a file to answer a page's file field with (or drop: script drop X Y)")
	flag.BoolVar(&co.moving, "moving", false, "(-client) the page animates: the steps begin after 3 s, not when it settles")
	flag.IntVar(&co.rate, "rate", 5, "(-client) the pictures a second asked at most (0-25)")
	flag.IntVar(&co.sound, "listen-sound", 0, "(-client) ask for the sound: 1 8-bit, 2 ADPCM; the pieces counted")
	flag.Usage = func() {
		fmt.Fprintf(os.Stderr, "usage: zenith-render [-listen ADDR:PORT] [-token-file FILE] [-firefox PATH] [-data DIR] [-sessions N] [-private] [-v]\n"+
			"       zenith-render -show-token | -version | -ping HOST[:PORT]\n"+
			"       zenith-render -client HOST[:PORT] [-o FILE.png] [-size WxH] [-script STEPS] URL\n")
		flag.PrintDefaults()
	}
	flag.Parse()
	if *showVersion {
		fmt.Printf("zenith-render %s (protocol %d)\n", version, protoVersion)
		return
	}
	dir := dataDir(*data)
	if a, err := filepath.Abs(dir); err == nil { // (Firefox takes only absolute folders: its profile, the downloads)
		dir = a
	}
	tf := *tokenFile
	if tf == "" {
		tf = filepath.Join(dir, "token")
	}
	if *ping != "" {
		os.Exit(runPing(*ping))
	}
	if *client != "" {
		if flag.NArg() != 1 {
			flag.Usage()
			os.Exit(2)
		}
		tok, _, err := loadToken(tf, false)
		if err != nil {
			fmt.Fprintf(os.Stderr, "zenith-render: the token: %v\n", err)
			os.Exit(1)
		}
		os.Exit(runClient(*client, tok, flag.Arg(0), *outPNG, *size, *script, *pens, *jsonOut, *ref, co))
	}
	if flag.NArg() != 0 {
		flag.Usage()
		os.Exit(2)
	}
	if *showToken {
		t, _, err := loadToken(tf, true)
		if err != nil {
			fmt.Fprintf(os.Stderr, "zenith-render: the token: %v\n", err)
			os.Exit(1)
		}
		fmt.Println(t)
		return
	}
	log.SetFlags(log.LstdFlags)
	log.SetPrefix("zenith-render: ")
	host, _, err := net.SplitHostPort(*listen)
	if err != nil {
		log.Fatalf("-listen %s: %v", *listen, err)
	}
	loopback := host == "127.0.0.1" || host == "::1" || host == "localhost"
	tok, made, err := loadToken(tf, true)
	if err != nil && !loopback {
		log.Fatalf("the token: %v (a server beyond 127.0.0.1 needs one)", err)
	}
	if made {
		log.Printf("a new token was made in %s:", tf)
		log.Printf("    %s", tok)
		log.Printf("put it in Zenith Web's list of render servers (Options, Rendering)")
	}
	exe, err := firefoxPath(*ffPath)
	if err != nil {
		log.Fatal(err)
	}
	if *sessions < 1 || *sessions > 64 {
		log.Fatal("-sessions: 1 to 64")
	}
	if *soundMode != "auto" && *soundMode != "off" {
		log.Fatal("-sound: auto or off")
	}
	s := &server{token: tok, ffPath: exe, data: dir, maxSess: *sessions, private: *private, verbose: *verbose,
		sessions: map[uint32]*session{}, owners: map[string]*session{}, fails: map[string][]time.Time{}}
	s.sound = newSound(*soundMode, dir, *verbose)
	if !s.sound.ok() {
		log.Printf("sound: not available (%s)", s.sound.why)
	}
	ln, err := net.Listen("tcp", *listen)
	if err != nil {
		log.Fatal(err)
	}
	log.Printf("%s listening on %s (Firefox: %s, data: %s)", version, ln.Addr(), exe, dir)
	sig := make(chan os.Signal, 1)
	signal.Notify(sig, os.Interrupt, syscall.SIGTERM)
	go func() {
		<-sig
		log.Printf("stopping")
		ln.Close()
		s.mu.Lock()
		for _, se := range s.sessions {
			m := newMsg(S_BYE)
			m.text("the render server is stopping")
			se.conn.SetWriteDeadline(time.Now().Add(time.Second))
			se.conn.Write(m.done())
			se.conn.Close()
		}
		ff := s.ff
		s.ff = nil
		s.mu.Unlock()
		if ff != nil {
			ff.Close()
		}
		s.sound.close()
		os.Exit(0)
	}()
	for {
		c, err := ln.Accept()
		if err != nil {
			if errors.Is(err, net.ErrClosed) {
				select {}
			}
			log.Printf("accept: %v", err)
			time.Sleep(100 * time.Millisecond)
			continue
		}
		go s.serve(c)
	}
}

func (s *server) load() (int, int) {
	s.mu.Lock()
	defer s.mu.Unlock()
	return len(s.sessions), s.maxSess
}

func (s *server) own(ctx string, se *session) {
	s.mu.Lock()
	s.owners[ctx] = se
	s.mu.Unlock()
}

func (s *server) disown(ctx string) {
	s.mu.Lock()
	delete(s.owners, ctx)
	s.mu.Unlock()
}

func (s *server) drop(se *session) {
	s.mu.Lock()
	delete(s.sessions, se.id)
	for c, o := range s.owners {
		if o == se {
			delete(s.owners, c)
		}
	}
	if len(s.sessions) == 0 && s.ff != nil {
		ff := s.ff
		if s.ffIdle != nil {
			s.ffIdle.Stop()
		}
		s.ffIdle = time.AfterFunc(5*time.Minute, func() {
			s.mu.Lock()
			if len(s.sessions) == 0 && s.ff == ff {
				s.ff = nil
				s.mu.Unlock()
				log.Printf("Firefox ended (no session for 5 minutes)")
				ff.Close()
				return
			}
			s.mu.Unlock()
		})
	}
	s.mu.Unlock()
	log.Printf("session %d ended", se.id)
}

// firefox: the running one, or a new one (started on the first session)
func (s *server) firefox() (*bidi, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.ffIdle != nil {
		s.ffIdle.Stop()
		s.ffIdle = nil
	}
	if s.ff != nil {
		select {
		case <-s.ff.dead:
			s.ff = nil
		default:
			return s.ff, nil
		}
	}
	t0 := time.Now()
	ff, err := startFirefox(s.ffPath, s.data, s.verbose, s.sound.env())
	if err != nil {
		return nil, err
	}
	ff.call("session.subscribe", map[string]any{"events": []string{"browsingContext.navigationStarted",
		"browsingContext.domContentLoaded", "browsingContext.load", "browsingContext.fragmentNavigated",
		"browsingContext.userPromptOpened", "browsingContext.contextCreated", "browsingContext.contextDestroyed"}})
	ff.call("session.subscribe", map[string]any{"events": []string{"browsingContext.historyUpdated"}})
	ff.call("session.subscribe", map[string]any{"events": []string{"browsingContext.downloadWillBegin"}})
	ff.call("session.subscribe", map[string]any{"events": []string{"browsingContext.downloadEnd"}})
	ff.call("session.subscribe", map[string]any{"events": []string{"input.fileDialogOpened"}})
	// (D124) downloads come into DATA/downloads, where the sessions follow them as they grow
	dl := filepath.Join(s.data, "downloads")
	os.RemoveAll(dl)
	os.MkdirAll(dl, 0o700)
	if _, err := ff.call("browser.setDownloadBehavior", map[string]any{"downloadBehavior": map[string]any{"type": "allowed",
		"destinationFolder": dl}}); err != nil {
		log.Printf("downloads: %v (the profile's download folder holds them instead)", err)
	}
	ff.onEvent(func(ev bidiEvent) {
		var p struct{ Context, OriginalOpener string }
		json.Unmarshal(ev.Params, &p)
		if s.verbose {
			log.Printf("event %s (%s)", ev.Method, p.Context)
		}
		s.mu.Lock()
		se := s.owners[p.Context]
		if se == nil && p.OriginalOpener != "" {
			se = s.owners[p.OriginalOpener]
		}
		s.mu.Unlock()
		if se != nil {
			select {
			case se.events <- ev:
			default: // (a session that does not keep up loses events; the next capture shows the page anyway)
			}
		}
	})
	log.Printf("Firefox started in %v", time.Since(t0).Round(time.Millisecond))
	s.ff = ff
	return ff, nil
}

// slowed: three wrong proofs from an address in a minute: it waits 30 s
func (s *server) slowed(addr string) bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	now := time.Now()
	var keep []time.Time
	for _, t := range s.fails[addr] {
		if now.Sub(t) < time.Minute {
			keep = append(keep, t)
		}
	}
	s.fails[addr] = keep
	return len(keep) >= 3 && now.Sub(keep[len(keep)-1]) < 30*time.Second
}

func (s *server) failed(addr string) {
	s.mu.Lock()
	s.fails[addr] = append(s.fails[addr], time.Now())
	s.mu.Unlock()
}

func refuse(c net.Conn, why int, text string) {
	m := newMsg(S_REFUSE)
	m.u8(why)
	m.text(text)
	c.SetWriteDeadline(time.Now().Add(5 * time.Second))
	c.Write(m.done())
	c.Close()
}

func (s *server) serve(c net.Conn) {
	addr, _, _ := net.SplitHostPort(c.RemoteAddr().String())
	if tc, ok := c.(*net.TCPConn); ok {
		tc.SetNoDelay(true)
	}
	var nonce [16]byte
	if _, err := rand.Read(nonce[:]); err != nil { // (the seal's keys hang on it: never a nonce that may repeat)
		log.Printf("the random source failed: %v", err)
		c.Close()
		return
	}
	h := newMsg(S_HELLO)
	h.u32(magicServer)
	h.u16(protoVersion)
	fl := 0
	if s.token != "" {
		fl |= 1 | shSeals
	}
	if s.sound != nil && s.sound.ok() {
		fl |= shSound
	}
	h.u16(fl)
	h.bytes(nonce[:])
	name, _ := os.Hostname()
	h.text("zenith-render " + version + " on " + name)
	c.SetDeadline(time.Now().Add(30 * time.Second))
	if _, err := c.Write(h.done()); err != nil {
		c.Close()
		return
	}
	br := bufio.NewReaderSize(c, 64<<10)
	for {
		t, p, err := readMsg(br, 4096)
		if err != nil {
			c.Close()
			return
		}
		r := &msgReader{b: p}
		switch t {
		case C_PING:
			id := r.u32()
			n, max := s.load()
			m := newMsg(S_PONG)
			m.u32(id)
			m.u8(n)
			m.u8(max)
			if _, err := c.Write(m.done()); err != nil {
				c.Close()
				return
			}
			continue
		case C_HELLO:
		default:
			refuse(c, refuseHello, "a hello first")
			return
		}
		if s.slowed(addr) {
			refuse(c, refuseToken, "too many wrong tokens: wait half a minute")
			return
		}
		ch, pf, err := parseHello(r)
		if err != nil {
			refuse(c, refuseHello, err.Error())
			return
		}
		if s.token != "" && !hmac.Equal(pf, proof(s.token, nonce[:])) {
			s.failed(addr)
			log.Printf("%s: a wrong token", addr)
			refuse(c, refuseToken, "the token is wrong")
			return
		}
		s.mu.Lock()
		busy := len(s.sessions) >= s.maxSess
		s.mu.Unlock()
		if busy {
			refuse(c, refuseBusy, "the render server is serving as many Amigas as it may")
			return
		}
		ff, err := s.firefox()
		if err != nil {
			log.Printf("firefox: %v", err)
			refuse(c, refuseRenderer, "the render server's Firefox could not start: "+err.Error())
			return
		}
		s.start(c, br, ff, ch, nonce[:])
		return
	}
}

func parseHello(r *msgReader) (clientHello, []byte, error) {
	var h clientHello
	if r.u32() != magicClient {
		return h, nil, errors.New("not a Zenith Web viewer")
	}
	if v := r.u16(); v != protoVersion {
		return h, nil, fmt.Errorf("protocol version %d (this server speaks %d: update the older of Zenith Web and zenith-render)", v, protoVersion)
	}
	h.flags = r.u16()
	h.codings = h.flags & 3
	pf := append([]byte{}, r.take(32)...)
	h.cnonce = append([]byte{}, r.take(16)...)
	h.w, h.h = r.u16(), r.u16()
	h.mode = r.u8()
	np := r.u16()
	if h.mode == 1 {
		if np < 2 || np > 256 {
			return h, nil, errors.New("2 to 256 pens")
		}
		for i := 0; i < np; i++ {
			c := r.take(3)
			h.pens = append(h.pens, uint32(c[0])<<16|uint32(c[1])<<8|uint32(c[2]))
		}
	} else if np >= 2 && np <= 256 {
		h.maxColour = np // mode 0: pens is the colours a rectangle at most (render-colours)
	}
	h.maxmsg = int(r.u32())
	h.zoom = r.u16()
	h.rate = r.u8()
	h.opts = r.u8()
	h.lang = r.text()
	h.name = r.text()
	if err := r.err(); err != nil {
		return h, nil, err
	}
	h.scale = 1
	if len(r.b) >= 1 && h.flags&cfD124 != 0 { // (D124: the trailing scale)
		if v := r.u8(); v >= 1 && v <= 4 {
			h.scale = v
		}
	}
	switch {
	case h.mode > 1:
		return h, nil, errors.New("colour mode 0 or 1")
	case h.w < 16 || h.h < 16 || h.w > 4096 || h.h > 4096:
		return h, nil, errors.New("a view of 16 to 4096 pixels each way")
	case h.maxmsg < 4096 || h.maxmsg > maxMessage:
		return h, nil, errors.New("maxmsg 4096 to 1048576")
	case h.zoom < 30 || h.zoom > 300:
		return h, nil, errors.New("zoom 30 to 300")
	case h.rate > 25:
		return h, nil, errors.New("rate 0 to 25")
	}
	return h, pf, nil
}

func (s *server) start(c net.Conn, br *bufio.Reader, ff *bidi, h clientHello, nonce []byte) {
	s.mu.Lock()
	s.nextID++
	id := s.nextID
	se := &session{id: id, srv: s, ff: ff, conn: c, out: bufio.NewWriterSize(c, 256<<10), hello: h,
		w: h.w, h: h.h, zoom: h.zoom, in: make(chan clientMsg, 64), events: make(chan bidiEvent, 256),
		verbose: s.verbose, fieldIDs: map[int]bool{}, done: make(chan struct{}),
		d124: h.flags&cfD124 != 0, scale: 1, born: time.Now()}
	if se.d124 {
		se.scale = h.scale
	}
	se.enc = newEncoder(h.mode, h.pens, h.maxColour, h.opts&optDither != 0, h.maxmsg)
	se.enc.codings = h.codings
	se.enc.scale = se.scale
	s.sessions[id] = se
	s.mu.Unlock()
	if s.private {
		if r, err := ff.call("browser.createUserContext", map[string]any{}); err == nil {
			var u struct{ UserContext string }
			json.Unmarshal(r, &u)
			se.userCx = u.UserContext
		}
	}
	c.SetDeadline(time.Time{})
	wf := 0
	if se.d124 {
		wf |= swD124
	}
	if s.token != "" && h.flags&cfSealAll != 0 {
		se.seal = swSealAll
	} else if s.token != "" && h.flags&cfSealPriv != 0 {
		se.seal = swSealPriv
	}
	wf |= se.seal
	w := newMsg(S_WELCOME)
	w.u32(id)
	w.u16(wf)
	se.send(w.done())
	se.flush()
	if se.seal != 0 { // (D124 section 8: from here on; the keys are new with every hello's nonce)
		se.sealOut = &sealer{key: sealKey(s.token, 'S', nonce, h.cnonce)}
		se.sealIn = &sealer{key: sealKey(s.token, 'C', nonce, h.cnonce)}
	}
	log.Printf("session %d: %s (%s), %dx%d, mode %d, zoom %d%%, scale %d, sealed %d", id, h.name, c.RemoteAddr(), h.w, h.h,
		h.mode, h.zoom, se.scale, se.seal)
	go func() {
		for {
			t, p, err := readMsg(br, maxMessage)
			select {
			case se.in <- clientMsg{t, p, err}:
			case <-se.done:
				return
			}
			if err != nil {
				return
			}
		}
	}()
	se.run()
}
