// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: the page's sound (DESIGN D124, docs/d124-remote-full.md section 6). Firefox plays into a PulseAudio
// null sink of the server's own (PULSE_SINK; the desktop's sound server, or a private pulseaudio in Docker); a
// session that asks for sound gets a recorder of the sink's monitor (parec, resampled by pulse to the client's rate),
// made 8-bit or IMA ADPCM and sent as S_AUDIO with the time of its first sample. One Firefox, one sink: the sound goes
// to one session at a time.
package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"log"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"time"
)

type soundSys struct {
	mu     sync.Mutex
	sink   string // the null sink's name ("" none)
	module string // its module's index (pactl unload-module)
	server string // PULSE_SERVER of a private pulseaudio ("" the desktop's)
	daemon *exec.Cmd
	why    string // why there is no sound
	owner  *session
}

func (ss *soundSys) ok() bool { return ss != nil && ss.sink != "" }

func (ss *soundSys) env() []string {
	if !ss.ok() {
		return nil
	}
	e := []string{"PULSE_SINK=" + ss.sink}
	if ss.server != "" {
		e = append(e, "PULSE_SERVER="+ss.server)
	}
	return e
}

func (ss *soundSys) pactl(args ...string) (string, error) {
	cmd := exec.Command("pactl", args...)
	if ss.server != "" {
		cmd.Env = append(os.Environ(), "PULSE_SERVER="+ss.server)
	}
	out, err := cmd.Output()
	return strings.TrimSpace(string(out)), err
}

// newSound makes the sink (mode "auto"), or says why there is none (mode "off", no pulse)
func newSound(mode, data string, verbose bool) *soundSys {
	ss := &soundSys{}
	if mode == "off" {
		ss.why = "sound is off on the render server (-sound off)"
		return ss
	}
	if runtime.GOOS != "linux" {
		ss.why = "sound is not captured on " + runtime.GOOS + " yet"
		return ss
	}
	if _, err := exec.LookPath("pactl"); err != nil {
		ss.why = "no PulseAudio or PipeWire tools (pactl) on the render server"
		return ss
	}
	if _, err := exec.LookPath("parec"); err != nil {
		ss.why = "no parec on the render server (pulseaudio-utils)"
		return ss
	}
	if _, err := ss.pactl("info"); err != nil {
		// no sound server to talk to (Docker, a service without a desktop): a private pulseaudio, if there is one
		pa, err := exec.LookPath("pulseaudio")
		if err != nil {
			ss.why = "no PulseAudio or PipeWire running, and no pulseaudio to start"
			return ss
		}
		dir := filepath.Join(data, "pulse")
		os.MkdirAll(dir, 0o700)
		sock := filepath.Join(dir, "native")
		os.Remove(sock)
		cmd := exec.Command(pa, "--daemonize=no", "--exit-idle-time=-1", "--disallow-exit=yes", "--system=no", "-n",
			"--load=module-native-protocol-unix auth-anonymous=1 socket="+sock, "--load=module-always-sink")
		cmd.Env = append(os.Environ(), "PULSE_RUNTIME_PATH="+dir, "PULSE_STATE_PATH="+dir, "HOME="+dir)
		if err := cmd.Start(); err != nil {
			ss.why = "pulseaudio could not start: " + err.Error()
			return ss
		}
		ss.daemon = cmd
		ss.server = "unix:" + sock
		for i := 0; i < 50; i++ {
			if _, err := ss.pactl("info"); err == nil {
				break
			}
			time.Sleep(100 * time.Millisecond)
		}
		if _, err := ss.pactl("info"); err != nil {
			ss.why = "the private pulseaudio does not answer"
			ss.close()
			return ss
		}
		log.Printf("sound: a private pulseaudio on %s", sock)
	}
	ss.sweep()
	name := fmt.Sprintf("zenith-render-%d", os.Getpid())
	idx, err := ss.pactl("load-module", "module-null-sink", "sink_name="+name, "rate=48000", "channels=2",
		"sink_properties=device.description=zenith-render")
	if err != nil {
		ss.why = "the null sink could not be made: " + err.Error()
		ss.close()
		return ss
	}
	ss.sink, ss.module = name, idx
	log.Printf("sound: Firefox plays into the null sink %s (module %s)", name, idx)
	return ss
}

// sweep unloads null sinks left by a server that died (zenith-render-PID with no such process)
func (ss *soundSys) sweep() {
	out, err := ss.pactl("list", "short", "modules")
	if err != nil {
		return
	}
	for _, l := range strings.Split(out, "\n") {
		i := strings.Index(l, "sink_name=zenith-render-")
		if i < 0 {
			continue
		}
		rest := l[i+len("sink_name=zenith-render-"):]
		if j := strings.IndexAny(rest, " \t"); j >= 0 {
			rest = rest[:j]
		}
		pid, err := strconv.Atoi(rest)
		if err != nil || pid == os.Getpid() {
			continue
		}
		if _, err := os.Stat(fmt.Sprintf("/proc/%d", pid)); err == nil {
			continue
		}
		f := strings.Fields(l)
		if len(f) > 0 {
			ss.pactl("unload-module", f[0])
			log.Printf("sound: the sink of an ended server (pid %d) removed", pid)
		}
	}
}

func (ss *soundSys) close() {
	if ss == nil {
		return
	}
	if ss.module != "" {
		ss.pactl("unload-module", ss.module)
		ss.module, ss.sink = "", ""
	}
	if ss.daemon != nil && ss.daemon.Process != nil {
		ss.daemon.Process.Kill()
		ss.daemon.Wait()
		ss.daemon = nil
	}
}

// take gives the sound to se (nil: why not)
func (ss *soundSys) take(se *session) error {
	if !ss.ok() {
		if ss == nil {
			return errors.New("no sound on the render server")
		}
		return errors.New(ss.why)
	}
	ss.mu.Lock()
	defer ss.mu.Unlock()
	if ss.owner != nil && ss.owner != se {
		return errors.New("the sound is with another Amiga")
	}
	ss.owner = se
	return nil
}

func (ss *soundSys) give(se *session) {
	if ss == nil {
		return
	}
	ss.mu.Lock()
	if ss.owner == se {
		ss.owner = nil
	}
	ss.mu.Unlock()
}

// soundRec: one session's recorder
type soundRec struct {
	cmd    *exec.Cmd
	stop   chan struct{}
	done   chan struct{}
	rate   int
	ch     int
	coding int
	sent   int // pieces sent (-v, tests)
}

const audioPieceMS = 40

func (s *session) soundOn(rate, ch, coding int) error {
	ss := s.srv.sound
	if err := ss.take(s); err != nil {
		return err
	}
	s.soundOff()
	cmd := exec.Command("parec", "--device="+ss.sink+".monitor", "--format=s16le", fmt.Sprintf("--rate=%d", rate),
		fmt.Sprintf("--channels=%d", ch), "--raw", "--latency-msec=20")
	if ss.server != "" {
		cmd.Env = append(os.Environ(), "PULSE_SERVER="+ss.server)
	}
	out, err := cmd.StdoutPipe()
	if err != nil {
		ss.give(s)
		return err
	}
	if err := cmd.Start(); err != nil {
		ss.give(s)
		return fmt.Errorf("parec: %v", err)
	}
	rec := &soundRec{cmd: cmd, stop: make(chan struct{}), done: make(chan struct{}), rate: rate, ch: ch, coding: coding}
	s.snd = rec
	go s.soundLoop(rec, bufio.NewReaderSize(out, 64<<10))
	s.logf("sound on: %d Hz, %d channels, coding %d", rate, ch, coding)
	return nil
}

func (s *session) soundOff() {
	rec := s.snd
	if rec == nil {
		return
	}
	s.snd = nil
	close(rec.stop)
	rec.cmd.Process.Kill()
	<-rec.done
	rec.cmd.Wait()
	s.srv.sound.give(s)
	s.logf("sound off (%d pieces sent)", rec.sent)
}

func (s *session) soundLoop(rec *soundRec, r io.Reader) {
	defer close(rec.done)
	frames := rec.rate * audioPieceMS / 1000
	buf := make([]byte, frames*rec.ch*2)
	pcm := make([]int16, frames*rec.ch)
	var st [2]adpcmState
	for {
		if _, err := io.ReadFull(r, buf); err != nil {
			return
		}
		select {
		case <-rec.stop:
			return
		default:
		}
		loud := false
		for i := range pcm {
			v := int16(uint16(buf[2*i]) | uint16(buf[2*i+1])<<8)
			pcm[i] = v
			if v > 127 || v < -128 {
				loud = true
			}
		}
		if !loud { // (silence is not sent: the Amiga's sound simply rests)
			continue
		}
		at := s.ms() - audioPieceMS - 20 // (the piece's first sample, as parec's latency puts it)
		m := newMsg(S_AUDIO)
		m.u32(at)
		m.u8(rec.coding)
		m.u8(rec.ch)
		m.u16(rec.rate)
		m.u16(frames)
		if rec.coding == 1 {
			for c := 0; c < rec.ch; c++ {
				m.s16(int(st[c].pred))
				m.u8(int(st[c].index))
				m.u8(0)
			}
			m.bytes(adpcmEncode(pcm, rec.ch, &st))
		} else {
			b := make([]byte, len(pcm))
			for i, v := range pcm {
				b[i] = byte(int8(max(-128, min(127, (int(v)+128)>>8))))
			}
			m.bytes(b)
		}
		if s.send(m.done()) != nil || s.flush() != nil {
			return
		}
		rec.sent++
	}
}

// IMA ADPCM (the IMA's 1992 recommendation): 4 bits a sample, the low nibble first; stereo interleaves the samples
var imaSteps = [89]int{7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
	73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
	724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
	4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385,
	24623, 27086, 29794, 32767}
var imaIndex = [16]int{-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8}

type adpcmState struct {
	pred  int16
	index uint8
}

func (a *adpcmState) step(code int) {
	st := imaSteps[a.index]
	d := st >> 3
	if code&4 != 0 {
		d += st
	}
	if code&2 != 0 {
		d += st >> 1
	}
	if code&1 != 0 {
		d += st >> 2
	}
	p := int(a.pred)
	if code&8 != 0 {
		p -= d
	} else {
		p += d
	}
	a.pred = int16(max(-32768, min(32767, p)))
	i := int(a.index) + imaIndex[code]
	a.index = uint8(max(0, min(88, i)))
}

func (a *adpcmState) encode(v int16) int {
	st := imaSteps[a.index]
	diff := int(v) - int(a.pred)
	code := 0
	if diff < 0 {
		code = 8
		diff = -diff
	}
	if diff >= st {
		code |= 4
		diff -= st
	}
	if diff >= st>>1 {
		code |= 2
		diff -= st >> 1
	}
	if diff >= st>>2 {
		code |= 1
	}
	a.step(code)
	return code
}

// adpcmEncode: interleaved samples (ch 1 or 2) -> nibbles, two a byte, the first in the low nibble
func adpcmEncode(pcm []int16, ch int, st *[2]adpcmState) []byte {
	out := make([]byte, (len(pcm)+1)/2)
	for i, v := range pcm {
		c := st[i%ch].encode(v)
		if i&1 == 0 {
			out[i/2] = byte(c)
		} else {
			out[i/2] |= byte(c << 4)
		}
	}
	return out
}

// adpcmDecode (the test client's and the tests'): -> 16-bit samples
func adpcmDecode(b []byte, n, ch int, st *[2]adpcmState) []int16 {
	out := make([]int16, n)
	for i := 0; i < n; i++ {
		c := int(b[i/2] >> (4 * uint(i&1)) & 15)
		a := &st[i%ch]
		a.step(c)
		out[i] = a.pred
	}
	return out
}
