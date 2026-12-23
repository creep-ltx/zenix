// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: WebDriver BiDi (W3C) spoken to a headless Firefox that this program starts (docs/d119-remote-render.md
// section 2): commands with ids and their answers, events handed to whoever listens. Firefox is started with a
// port chosen here and the session opened at ws://127.0.0.1:PORT/session.
package main

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"sync"
	"time"
)

type bidiEvent struct {
	Method string          `json:"method"`
	Params json.RawMessage `json:"params"`
}

type bidi struct {
	ws      *wsConn
	mu      sync.Mutex
	next    int
	waiting map[int]chan bidiReply
	evmu    sync.Mutex
	evfn    []func(bidiEvent)
	dead    chan struct{}
	cmd     *exec.Cmd
	errOnce sync.Once
	err     error
}

type bidiReply struct {
	Result json.RawMessage
	Err    error
}

type bidiError struct {
	Kind, Message string
}

func (e *bidiError) Error() string { return "firefox: " + e.Kind + ": " + e.Message }

// firefoxPath finds Firefox: the option, then PATH, then the usual places on each system.
func firefoxPath(opt string) (string, error) {
	if opt != "" {
		return opt, nil
	}
	for _, n := range []string{"firefox", "firefox-esr"} {
		if p, err := exec.LookPath(n); err == nil {
			return p, nil
		}
	}
	var cands []string
	switch runtime.GOOS {
	case "windows":
		for _, v := range []string{"ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"} {
			if d := os.Getenv(v); d != "" {
				cands = append(cands, filepath.Join(d, "Mozilla Firefox", "firefox.exe"))
			}
		}
	case "darwin":
		cands = append(cands, "/Applications/Firefox.app/Contents/MacOS/firefox")
		if h, err := os.UserHomeDir(); err == nil {
			cands = append(cands, filepath.Join(h, "Applications/Firefox.app/Contents/MacOS/firefox"))
		}
	default:
		cands = append(cands, "/usr/lib/firefox/firefox", "/usr/lib/firefox-esr/firefox-esr", "/opt/firefox/firefox")
	}
	for _, c := range cands {
		if st, err := os.Stat(c); err == nil && !st.IsDir() {
			return c, nil
		}
	}
	return "", errors.New("Firefox was not found: install it, or give its program with -firefox PATH")
}

// the profile's preferences: quiet, no updates, nothing downloaded, sound off (section 4)
const userJS = `// written by zenith-render at every start
user_pref("browser.shell.checkDefaultBrowser", false);
user_pref("browser.startup.homepage_override.mstone", "ignore");
user_pref("browser.aboutwelcome.enabled", false);
user_pref("startup.homepage_welcome_url", "");
user_pref("browser.startup.page", 0);
user_pref("app.update.auto", false);
user_pref("app.update.enabled", false);
user_pref("app.update.disabledForTesting", true);
user_pref("toolkit.telemetry.enabled", false);
user_pref("toolkit.telemetry.unified", false);
user_pref("datareporting.healthreport.uploadEnabled", false);
user_pref("datareporting.policy.dataSubmissionEnabled", false);
user_pref("browser.newtabpage.enabled", false);
user_pref("browser.tabs.warnOnClose", false);
user_pref("browser.download.useDownloadDir", true);
user_pref("browser.download.folderList", 2);
user_pref("browser.download.always_ask_before_handling_new_types", false);
user_pref("browser.download.start_downloads_in_tmp_dir", false);
user_pref("general.smoothScroll", false);
user_pref("media.autoplay.blocking_policy", 0);
user_pref("pdfjs.disabled", false);
user_pref("remote.active-protocols", 1);
user_pref("signon.rememberSignons", false);
user_pref("browser.translations.automaticallyPopup", false);
user_pref("extensions.update.enabled", false);
user_pref("browser.safebrowsing.malware.enabled", false);
user_pref("browser.safebrowsing.phishing.enabled", false);
user_pref("layout.css.devPixelsPerPx", "-1.0");
`

// startFirefox starts Firefox with its profile in dir and connects to its BiDi.
func startFirefox(exe, dir string, verbose bool, soundEnv []string) (*bidi, error) {
	prof := filepath.Join(dir, "profile")
	if err := os.MkdirAll(prof, 0o700); err != nil {
		return nil, err
	}
	dl := filepath.Join(dir, "downloads")
	os.MkdirAll(dl, 0o700)
	js := userJS + fmt.Sprintf("user_pref(\"browser.download.dir\", %q);\n", dl)
	if len(soundEnv) > 0 { // (D124: Firefox plays into the server's own null sink, so it may play)
		js += "user_pref(\"media.volume_scale\", \"1.0\");\nuser_pref(\"media.autoplay.default\", 0);\n"
	} else {
		js += "user_pref(\"media.volume_scale\", \"0.0\");\nuser_pref(\"media.autoplay.default\", 5);\n"
	}
	if err := os.WriteFile(filepath.Join(prof, "user.js"), []byte(js), 0o600); err != nil {
		return nil, err
	}
	// a free port chosen here (the address is then known without reading Firefox's words: on Windows its error stream
	// may not reach a pipe); its "listening on" line is still taken when it comes
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return nil, err
	}
	port := l.Addr().(*net.TCPAddr).Port
	l.Close()
	cmd := exec.Command(exe, "--headless", "--no-remote", fmt.Sprintf("--remote-debugging-port=%d", port), "--profile", prof,
		"about:blank")
	cmd.Env = append(append(os.Environ(), "MOZ_HEADLESS=1", "MOZ_CRASHREPORTER_DISABLE=1"), soundEnv...)
	stderr, err := cmd.StderrPipe()
	if err != nil {
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		return nil, fmt.Errorf("firefox: %v", err)
	}
	exited := make(chan struct{})
	go func() {
		sc := bufio.NewScanner(stderr)
		sc.Buffer(make([]byte, 64<<10), 1<<20)
		for sc.Scan() {
			if verbose {
				log.Printf("firefox: %s", sc.Text())
			}
		}
		io.Copy(io.Discard, stderr)
	}()
	var waitErr error
	go func() {
		waitErr = cmd.Wait()
		close(exited)
	}()
	var ws *wsConn
	deadline := time.Now().Add(60 * time.Second)
	for {
		ws, err = wsDial(fmt.Sprintf("ws://127.0.0.1:%d/session", port), 2*time.Second)
		if err == nil {
			break
		}
		select {
		case <-exited:
			return nil, fmt.Errorf("firefox ended at its start (%v)", waitErr)
		case <-time.After(250 * time.Millisecond):
		}
		if time.Now().After(deadline) {
			cmd.Process.Kill()
			<-exited
			return nil, errors.New("firefox: its WebDriver BiDi port did not open within 60 s")
		}
	}
	b := &bidi{ws: ws, waiting: map[int]chan bidiReply{}, dead: make(chan struct{}), cmd: cmd}
	go b.readLoop()
	go func() {
		<-exited
		b.fail(errors.New("firefox ended"))
	}()
	if _, err := b.call("session.new", map[string]any{"capabilities": map[string]any{
		"alwaysMatch": map[string]any{"acceptInsecureCerts": false, "unhandledPromptBehavior": map[string]any{"default": "ignore"}},
	}}); err != nil {
		b.Close()
		return nil, err
	}
	return b, nil
}

func (b *bidi) fail(err error) {
	b.errOnce.Do(func() {
		b.err = err
		close(b.dead)
		b.mu.Lock()
		for id, ch := range b.waiting {
			ch <- bidiReply{Err: err}
			delete(b.waiting, id)
		}
		b.mu.Unlock()
	})
}

func (b *bidi) Close() {
	b.call("browser.close", map[string]any{})
	b.ws.Close()
	if b.cmd.Process != nil {
		done := make(chan struct{})
		go func() {
			select {
			case <-done:
			case <-time.After(5 * time.Second):
				b.cmd.Process.Kill()
			}
		}()
		<-b.dead
		close(done)
	}
}

func (b *bidi) readLoop() {
	for {
		m, err := b.ws.ReadMessage()
		if err != nil {
			b.fail(fmt.Errorf("firefox: the BiDi connection: %v", err))
			return
		}
		var head struct {
			Type    string          `json:"type"`
			ID      *int            `json:"id"`
			Result  json.RawMessage `json:"result"`
			Error   string          `json:"error"`
			Message string          `json:"message"`
			Method  string          `json:"method"`
			Params  json.RawMessage `json:"params"`
		}
		if json.Unmarshal(m, &head) != nil {
			continue
		}
		if head.Type == "event" || (head.ID == nil && head.Method != "") {
			b.evmu.Lock()
			fns := append([]func(bidiEvent){}, b.evfn...)
			b.evmu.Unlock()
			for _, f := range fns {
				f(bidiEvent{Method: head.Method, Params: head.Params})
			}
			continue
		}
		if head.ID == nil {
			continue
		}
		b.mu.Lock()
		ch := b.waiting[*head.ID]
		delete(b.waiting, *head.ID)
		b.mu.Unlock()
		if ch == nil {
			continue
		}
		if head.Type == "error" || head.Error != "" {
			ch <- bidiReply{Err: &bidiError{head.Error, head.Message}}
		} else {
			ch <- bidiReply{Result: head.Result}
		}
	}
}

// onEvent adds a listener for every event (it must not block).
func (b *bidi) onEvent(f func(bidiEvent)) {
	b.evmu.Lock()
	b.evfn = append(b.evfn, f)
	b.evmu.Unlock()
}

func (b *bidi) call(method string, params any) (json.RawMessage, error) {
	return b.callTimeout(method, params, 60*time.Second)
}

func (b *bidi) callTimeout(method string, params any, t time.Duration) (json.RawMessage, error) {
	b.mu.Lock()
	if b.err != nil {
		b.mu.Unlock()
		return nil, b.err
	}
	b.next++
	id := b.next
	ch := make(chan bidiReply, 1)
	b.waiting[id] = ch
	b.mu.Unlock()
	msg, err := json.Marshal(map[string]any{"id": id, "method": method, "params": params})
	if err != nil {
		return nil, err
	}
	if err := b.ws.WriteText(msg); err != nil {
		b.fail(err)
		return nil, err
	}
	select {
	case r := <-ch:
		return r.Result, r.Err
	case <-time.After(t):
		b.mu.Lock()
		delete(b.waiting, id)
		b.mu.Unlock()
		return nil, fmt.Errorf("firefox: %s took more than %v", method, t)
	}
}
