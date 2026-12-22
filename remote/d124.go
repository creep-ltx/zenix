// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: what D124 added to a session (docs/d124-remote-full.md): downloads streamed to the Amiga as Firefox
// writes them, files sent from the Amiga into a page's file field or dropped on it, the clipboard, keys pressed and
// released, the picture's scale and the sound switched on and off.
package main

import (
	"encoding/json"
	"fmt"
	"io"
	"log"
	"math"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

const (
	dlPiece  = 16 << 10 // a S_DLDATA's bytes at most
	dlWindow = 64 << 10 // bytes sent and not yet acknowledged at most
	dlMax    = 4        // downloads of a session at once
	upMax    = 16       // files an upload
	upBig    = 1 << 30  // a file's bytes at most
)

type download struct {
	id      uint32
	ffID    string // Firefox's
	name    string // suggested
	refused bool   // a viewer without D124: removed when Firefox ends it
	final   string // the file's path, once Firefox says it (downloadEnd)
	status  string // downloadEnd's ("complete", "canceled") once it came
	acked   atomic.Int64
	stopped atomic.Bool
	wake    chan struct{}
	mu      sync.Mutex
}

type fileAsk struct {
	ctx, el  string
	multiple bool
}

type upload struct {
	id       uint32
	kind     int
	x, y     int
	n        int
	dir      string
	paths    []string
	f        *os.File
	size, at int64
	bad      string
}

// claimed: the .part files the sessions follow (several sessions may download files of one name)
var claimed sync.Map

func (s *session) dlDir() string { return filepath.Join(s.srv.data, "downloads") }

func (s *session) status(f string, a ...any) {
	m := newMsg(S_STATUS)
	m.text(fmt.Sprintf(f, a...))
	s.send(m.done())
	s.flush()
}

func (s *session) eventD124(ev bidiEvent) {
	var p struct {
		Context           string
		Download          string
		SuggestedFilename string
		URL               string
		Status            string
		Filepath          string
		Multiple          bool
		Element           struct {
			SharedId string
			Value    struct {
				Attributes map[string]string
			}
		}
	}
	json.Unmarshal(ev.Params, &p)
	switch ev.Method {
	case "browsingContext.downloadWillBegin":
		s.loading = false // (the navigation that became a download never loads)
		s.kick()
		if s.dls == nil {
			s.dls = map[uint32]*download{}
		}
		s.dlNext++
		d := &download{id: s.dlNext, ffID: p.Download, name: p.SuggestedFilename, wake: make(chan struct{}, 1)}
		if !s.d124 || len(s.liveDownloads()) >= dlMax {
			d.refused = true
			s.dls[d.id] = d
			if !s.d124 {
				s.status("A download was refused (this viewer does not take files from the render server)")
			} else {
				s.status("A download was refused: %d at once at most", dlMax)
			}
			return
		}
		s.dls[d.id] = d
		m := newMsg(S_DLBEGIN)
		m.u32(d.id)
		m.u32(0xFFFFFFFF)
		m.u32(0xFFFFFFFF)
		m.text(cleanName(p.SuggestedFilename))
		m.text(p.URL)
		s.send(m.done())
		s.flush()
		s.logf("download %d: %s (%s)", d.id, p.SuggestedFilename, p.URL)
		go s.follow(d)
	case "browsingContext.downloadEnd":
		for _, d := range s.dls {
			if d.ffID != p.Download {
				continue
			}
			d.mu.Lock()
			d.final, d.status = p.Filepath, p.Status
			if d.status == "" {
				d.status = "canceled"
			}
			d.mu.Unlock()
			select {
			case d.wake <- struct{}{}:
			default:
			}
			if d.refused && d.final != "" {
				os.Remove(d.final)
				delete(s.dls, d.id)
			}
		}
	case "input.fileDialogOpened":
		if !s.d124 || p.Element.SharedId == "" {
			return
		}
		if s.asks == nil {
			s.asks = map[uint32]fileAsk{}
		}
		s.askNext++
		s.asks[s.askNext] = fileAsk{ctx: p.Context, el: p.Element.SharedId, multiple: p.Multiple}
		m := newMsg(S_FILEASK)
		m.u32(s.askNext)
		fl := 0
		if p.Multiple {
			fl = 1
		}
		m.u8(fl)
		m.text(p.Element.Value.Attributes["accept"])
		s.send(m.done())
		s.flush()
		s.logf("file field %d asked (several %v)", s.askNext, p.Multiple)
	}
}

func (s *session) liveDownloads() []*download {
	var l []*download
	for _, d := range s.dls {
		if !d.refused {
			l = append(l, d)
		}
	}
	return l
}

// cleanName: a file's name without folders or control characters
func cleanName(n string) string {
	n = filepath.Base(strings.ReplaceAll(n, "\\", "/"))
	n = strings.Map(func(r rune) rune {
		if r < 32 || r == 127 {
			return '_'
		}
		return r
	}, n)
	n = strings.TrimLeft(n, ".")
	if n == "" || n == "/" {
		n = "download"
	}
	return n
}

// findPart: the .part file of a download Firefox is still writing (the newest of its name's stem not followed yet)
func (s *session) findPart(d *download) string {
	ents, err := os.ReadDir(s.dlDir())
	if err != nil {
		return ""
	}
	stem := strings.TrimSuffix(d.name, filepath.Ext(d.name))
	best, bt := "", time.Time{}
	for _, e := range ents {
		n := e.Name()
		if !strings.HasSuffix(n, ".part") || !strings.HasPrefix(n, stem) {
			continue
		}
		p := filepath.Join(s.dlDir(), n)
		if o, ok := claimed.Load(p); ok && o != d {
			continue
		}
		if fi, err := e.Info(); err == nil && fi.ModTime().After(bt) {
			best, bt = p, fi.ModTime()
		}
	}
	return best
}

// follow streams a download to the client as Firefox writes it (one goroutine a download)
func (s *session) follow(d *download) {
	var f *os.File
	var part string
	var sent int64
	end := func(code int, why string) {
		m := newMsg(S_DLEND)
		m.u32(d.id)
		m.u8(code)
		m.u32(uint32(sent >> 32))
		m.u32(uint32(sent))
		m.text(why)
		s.send(m.done())
		s.flush()
		s.logf("download %d ended (%d, %d bytes): %s", d.id, code, sent, why)
	}
	defer func() {
		if f != nil {
			f.Close()
		}
		if part != "" {
			claimed.Delete(part)
		}
		// the server's copy goes when Firefox has let it go (at once, or at its end)
		for i := 0; i < 600; i++ {
			d.mu.Lock()
			fin, st := d.final, d.status
			d.mu.Unlock()
			if st != "" {
				if fin != "" {
					os.Remove(fin)
				}
				break
			}
			select {
			case <-s.done:
				return
			case <-d.wake:
			case <-time.After(time.Second):
			}
		}
	}()
	buf := make([]byte, min(dlPiece, s.hello.maxmsg-64))
	for {
		select {
		case <-s.done:
			return
		default:
		}
		if d.stopped.Load() {
			end(2, "stopped")
			return
		}
		d.mu.Lock()
		fin, st := d.final, d.status
		d.mu.Unlock()
		if st != "" && st != "complete" {
			end(1, "Firefox could not fetch it ("+st+")")
			return
		}
		if f == nil {
			name := ""
			if st == "complete" {
				name = fin
			} else if part = s.findPart(d); part != "" {
				claimed.Store(part, d)
				name = part
			}
			if name != "" {
				var err error
				if f, err = os.Open(name); err != nil {
					f = nil
				} else if part != "" && name != part {
					claimed.Delete(part)
					part = ""
				}
			}
		}
		progressed := false
		for f != nil && sent-d.acked.Load() < dlWindow {
			n, err := f.Read(buf)
			if n > 0 {
				m := newMsg(S_DLDATA)
				m.u32(d.id)
				m.bytes(buf[:n])
				if s.send(m.done()) != nil || s.flush() != nil {
					return
				}
				sent += int64(n)
				progressed = true
			}
			if err == io.EOF || n == 0 {
				if st == "complete" {
					// (the file was renamed under the open one: the same file; at its end, done)
					if fi, e2 := os.Stat(fin); e2 != nil || fi.Size() <= sent {
						end(0, "")
						return
					}
				}
				break
			}
			if err != nil {
				end(1, err.Error())
				return
			}
		}
		if progressed {
			continue
		}
		select {
		case <-s.done:
			return
		case <-d.wake:
		case <-time.After(100 * time.Millisecond):
		}
	}
}

func (s *session) handleD124(t byte, r *msgReader) bool {
	switch t {
	case C_KEYEV:
		op, k, q := r.u8(), r.u32(), r.u16()
		if r.err() != nil {
			return false
		}
		v := keyValue(k)
		if v == "" {
			return true
		}
		if s.keysDown == nil {
			s.keysDown = map[string]bool{}
		}
		if op == 1 {
			s.keysDown[v] = true
			s.actions(q, map[string]any{"type": "key", "id": "keys", "actions": []any{map[string]any{"type": "keyDown", "value": v}}})
		} else if s.keysDown[v] {
			delete(s.keysDown, v)
			s.actions(0, map[string]any{"type": "key", "id": "keys", "actions": []any{map[string]any{"type": "keyUp", "value": v}}})
		}
		s.kick()
	case C_DLACK:
		id, n := r.u32(), r.u32()
		if d := s.dls[id]; d != nil {
			// (the client counts 32 bits: the high part is the server's)
			cur := d.acked.Load()
			full := cur&^0xFFFFFFFF | int64(n)
			if full < cur {
				full += 1 << 32
			}
			d.acked.Store(full)
			select {
			case d.wake <- struct{}{}:
			default:
			}
		}
	case C_DLSTOP:
		if d := s.dls[r.u32()]; d != nil {
			d.stopped.Store(true)
			select {
			case d.wake <- struct{}{}:
			default:
			}
		}
	case C_UPBEGIN:
		id, kind, x, y, n := r.u32(), r.u8(), r.s16(), r.s16(), r.u8()
		if r.err() != nil || kind < 1 || kind > 2 || n > upMax {
			return false
		}
		s.upClose()
		if kind == 1 {
			if _, ok := s.asks[id]; !ok {
				return true
			}
		}
		if n == 0 {
			s.logf("file field %d: nothing chosen", id)
			delete(s.asks, id)
			return true
		}
		dir := filepath.Join(s.srv.data, "uploads", fmt.Sprintf("s%d", s.id), fmt.Sprintf("%d-%d", kind, time.Now().UnixNano()))
		if err := os.MkdirAll(dir, 0o700); err != nil {
			s.sendError(4, "The render server cannot take the file: "+err.Error())
			return true
		}
		s.ups = &upload{id: id, kind: kind, x: x, y: y, n: n, dir: dir}
	case C_UPFILE:
		hi, lo, name := r.u32(), r.u32(), r.text()
		u := s.ups
		if r.err() != nil || u == nil {
			return u == nil
		}
		if u.f != nil {
			u.f.Close()
			u.f = nil
		}
		size := int64(hi)<<32 | int64(lo)
		if len(u.paths) >= u.n || size > upBig {
			u.bad = "too many or too big"
			return true
		}
		p := filepath.Join(u.dir, cleanName(name))
		for i := 1; ; i++ { // (two files of one name: the second gets a number)
			if _, err := os.Stat(p); err != nil {
				break
			}
			p = filepath.Join(u.dir, fmt.Sprintf("%d-%s", i, cleanName(name)))
		}
		f, err := os.OpenFile(p, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
		if err != nil {
			u.bad = err.Error()
			return true
		}
		u.f, u.size, u.at = f, size, 0
		u.paths = append(u.paths, p)
	case C_UPDATA:
		u := s.ups
		if u == nil || u.f == nil {
			return true
		}
		if u.at+int64(len(r.b)) > u.size {
			u.bad = "more bytes than the file's size"
			return true
		}
		if _, err := u.f.Write(r.b); err != nil {
			u.bad = err.Error()
		}
		u.at += int64(len(r.b))
	case C_UPEND:
		ok := r.u8() == 1
		s.upFinish(ok)
	case C_CLIP:
		op := r.u8()
		switch op {
		case 1, 3:
			txt, err := s.callJS(jsSelection, map[string]any{"type": "boolean", "value": op == 3})
			if err != nil {
				s.logf("clipboard: %v", err)
			}
			m := newMsg(S_CLIP)
			m.text(txt)
			s.send(m.done())
			s.flush()
			s.logf("clipboard: %d bytes copied", len(txt))
		case 2:
			txt := r.text()
			if r.err() != nil {
				return false
			}
			res, err := s.callJS(jsPaste, map[string]any{"type": "string", "value": txt})
			if err != nil || res != "ok" { // (no editable place took it: typed as keys)
				var a []any
				for _, c := range txt {
					if v := keyValue(uint32(c)); v != "" {
						a = append(a, map[string]any{"type": "keyDown", "value": v}, map[string]any{"type": "keyUp", "value": v})
					}
				}
				if len(a) > 0 {
					s.actions(0, map[string]any{"type": "key", "id": "keys", "actions": a})
				}
			}
			s.logf("clipboard: %d bytes pasted (%s)", len(txt), res)
		}
		s.kick()
	case C_SOUND:
		on, rate, ch, coding := r.u8(), r.u16(), r.u8(), r.u8()
		if r.err() != nil {
			return false
		}
		m := newMsg(S_SOUND)
		if on == 0 {
			s.soundOff()
			m.u8(0)
			m.text("")
		} else if rate < 4000 || rate > 28000 || ch < 1 || ch > 2 || coding > 1 {
			m.u8(2)
			m.text("a sound format the server does not make")
		} else if err := s.soundOn(rate, ch, coding); err != nil {
			m.u8(2)
			m.text(err.Error())
			s.logf("sound: %v", err)
		} else {
			m.u8(1)
			m.text(fmt.Sprintf("%d Hz", rate))
		}
		s.send(m.done())
		s.flush()
	case C_SCALE:
		v := r.u8()
		if v < 1 || v > 4 {
			return false
		}
		s.scale = v
		s.enc.scale = v
		s.setViewport(s.ctx())
		s.enc.reset()
		s.haveSY = false
		s.kick()
	}
	return true
}

func (s *session) upClose() {
	if s.ups != nil && s.ups.f != nil {
		s.ups.f.Close()
	}
	s.ups = nil
}

// upFinish hands the files to the page: the file field asked for them, or a drop at the place given
func (s *session) upFinish(ok bool) {
	u := s.ups
	if u == nil {
		return
	}
	if u.f != nil {
		u.f.Close()
		u.f = nil
	}
	s.ups = nil
	if !ok || u.bad != "" || len(u.paths) == 0 {
		if u.bad != "" {
			s.sendError(4, "The file was not sent: "+u.bad)
		}
		return
	}
	if u.kind == 1 {
		a := s.asks[u.id]
		delete(s.asks, u.id)
		if !a.multiple && len(u.paths) > 1 {
			u.paths = u.paths[:1]
		}
		_, err := s.ff.call("input.setFiles", map[string]any{"context": a.ctx, "element": map[string]any{"sharedId": a.el},
			"files": u.paths})
		if err != nil {
			s.sendError(4, "The page did not take the file: "+err.Error())
			return
		}
	} else {
		z := s.z()
		r, err := s.ff.call("script.callFunction", map[string]any{"functionDeclaration": jsDropField, "awaitPromise": false,
			"target": map[string]any{"context": s.ctx()}, "resultOwnership": "root"})
		var el struct {
			Result struct{ SharedId string }
		}
		if err == nil {
			json.Unmarshal(r, &el)
		}
		if el.Result.SharedId == "" {
			s.sendError(4, "The page did not take the drop")
			return
		}
		if _, err := s.ff.call("input.setFiles", map[string]any{"context": s.ctx(), "element": map[string]any{"sharedId": el.Result.SharedId},
			"files": u.paths}); err != nil {
			s.sendError(4, "The page did not take the drop: "+err.Error())
			return
		}
		s.callJS(jsDrop, map[string]any{"sharedId": el.Result.SharedId},
			map[string]any{"type": "number", "value": math.Round(float64(u.x) / z)},
			map[string]any{"type": "number", "value": math.Round(float64(u.y) / z)})
	}
	s.status("Sent %s", filepath.Base(u.paths[0]))
	s.logf("upload: %d files handed to the page (kind %d)", len(u.paths), u.kind)
	s.kick()
}

func (s *session) d124End() {
	s.soundOff()
	s.upClose()
	for _, d := range s.dls {
		d.stopped.Store(true)
	}
	os.RemoveAll(filepath.Join(s.srv.data, "uploads", fmt.Sprintf("s%d", s.id)))
	if s.verbose && len(s.dls) > 0 {
		log.Printf("session %d: %d downloads", s.id, len(s.dls))
	}
}

// the page's selection (cut: taken out of a field or an editor)
const jsSelection = `function(cut) {
  const el = document.activeElement;
  let t = '';
  if (el && (el.tagName === 'TEXTAREA' || (el.tagName === 'INPUT' && typeof el.selectionStart === 'number'))) {
    t = el.value.substring(el.selectionStart, el.selectionEnd);
    if (cut && t && !el.readOnly) { document.execCommand('delete'); }
  } else {
    t = String(getSelection());
    if (cut && t) document.execCommand('delete');
  }
  return t.slice(0, 8000);
}`

// paste: as the page's own paste would put it (an editable focus), else 'none'
const jsPaste = `function(t) {
  const el = document.activeElement;
  const editable = el && (el.isContentEditable || el.tagName === 'TEXTAREA' || el.tagName === 'INPUT');
  if (!editable) return 'none';
  return document.execCommand('insertText', false, t) ? 'ok' : 'none';
}`

// a hidden file field for a drop's files
const jsDropField = `function() {
  const i = document.createElement('input');
  i.type = 'file'; i.multiple = true; i.style.display = 'none';
  document.documentElement.appendChild(i);
  return i;
}`

// the drop: dragenter, dragover and drop at x, y with the field's files, then the field goes
const jsDrop = `function(i, x, y) {
  const dt = new DataTransfer();
  for (const f of i.files) dt.items.add(f);
  const t = document.elementFromPoint(x, y) || document.body;
  const o = { bubbles: true, cancelable: true, clientX: x, clientY: y, dataTransfer: dt };
  t.dispatchEvent(new DragEvent('dragenter', o));
  t.dispatchEvent(new DragEvent('dragover', o));
  t.dispatchEvent(new DragEvent('drop', o));
  i.remove();
  return 'ok';
}`
