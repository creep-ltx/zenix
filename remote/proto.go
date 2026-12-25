// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: the protocol between the render server and the Amiga's viewer, version 1 (docs/d119-remote-render.md
// section 5). Every message: a 4-byte length (the type and the payload), a type byte, the payload; big-endian.
package main

import (
	"crypto/hmac"
	"crypto/sha256"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
)

const (
	protoVersion = 2          // 2 (audit 2026-12-24 userland-05): C_HELLO carries the viewer's nonce, the seal's keys hang on both
	magicServer  = 0x5A575253 // "ZWRS"
	magicClient  = 0x5A575243 // "ZWRC"
	defaultPort  = 8119
	maxMessage   = 1 << 20
	maxText      = 8192
	proofLabel   = "zenith-render 1"
)

// message types (section 5)
const (
	S_HELLO   = 1
	C_HELLO   = 2
	S_WELCOME = 3
	S_REFUSE  = 4
	C_PING    = 5
	S_PONG    = 6

	C_OPEN    = 16
	C_NAV     = 17
	C_SIZE    = 18
	C_POINTER = 19
	C_SCROLL  = 20
	C_KEY     = 21
	C_TEXT    = 22
	C_FIELD   = 23
	C_ACK     = 24
	C_DIALOG  = 25
	C_ZOOM    = 26
	C_REFRESH = 27
	C_TAB     = 28
	C_BYE     = 29

	S_FRAME  = 32
	S_FILL   = 33
	S_COPY   = 34
	S_PIXELS = 35
	S_END    = 36
	S_LINKS  = 37
	S_FIELDS = 38
	S_STATE  = 39
	S_STATUS = 40
	S_DIALOG = 41
	S_ERROR  = 42
	S_TABS   = 43
	S_BYE    = 44

	// D124 (docs/d124-remote-full.md section 7)
	C_KEYEV   = 48
	C_DLACK   = 49
	C_DLSTOP  = 50
	C_UPBEGIN = 51
	C_UPFILE  = 52
	C_UPDATA  = 53
	C_UPEND   = 54
	C_CLIP    = 55
	C_SOUND   = 56
	C_SCALE   = 57

	S_DLBEGIN = 64
	S_DLDATA  = 65
	S_DLEND   = 66
	S_FILEASK = 67
	S_CLIP    = 68
	S_AUDIO   = 69
	S_SOUND   = 70
)

// S_REFUSE's reasons
const (
	refuseToken    = 1
	refuseVersion  = 2
	refuseBusy     = 3
	refuseHello    = 4
	refuseRenderer = 5
)

// C_HELLO's options
const (
	optDither = 1
	optLinks  = 2
	optFields = 4
	optLocal  = 8
)

// C_KEY's special keys: 0x10000 + n
const keySpecial = 0x10000

// proof is HMAC-SHA256(token, nonce || "zenith-render 1").
func proof(token string, nonce []byte) []byte {
	m := hmac.New(sha256.New, []byte(token))
	m.Write(nonce)
	m.Write([]byte(proofLabel))
	return m.Sum(nil)
}

// msgWriter builds one message.
type msgWriter struct{ b []byte }

func newMsg(t byte) *msgWriter    { return &msgWriter{b: []byte{0, 0, 0, 0, t}} }
func (m *msgWriter) u8(v int)     { m.b = append(m.b, byte(v)) }
func (m *msgWriter) u16(v int)    { m.b = binary.BigEndian.AppendUint16(m.b, uint16(v)) }
func (m *msgWriter) s16(v int)    { m.b = binary.BigEndian.AppendUint16(m.b, uint16(int16(v))) }
func (m *msgWriter) u32(v uint32) { m.b = binary.BigEndian.AppendUint32(m.b, v) }
func (m *msgWriter) bytes(p []byte) {
	m.b = append(m.b, p...)
}
func (m *msgWriter) text(s string) {
	if len(s) > maxText {
		s = cutUTF8(s, maxText)
	}
	m.u16(len(s))
	m.b = append(m.b, s...)
}
func (m *msgWriter) done() []byte {
	binary.BigEndian.PutUint32(m.b, uint32(len(m.b)-4))
	return m.b
}

func cutUTF8(s string, n int) string {
	if len(s) <= n {
		return s
	}
	for n > 0 && s[n]&0xC0 == 0x80 {
		n--
	}
	return s[:n]
}

// readMsg reads one message (at most max bytes after the length).
func readMsg(r io.Reader, max int) (byte, []byte, error) {
	var h [4]byte
	if _, err := io.ReadFull(r, h[:]); err != nil {
		return 0, nil, err
	}
	n := binary.BigEndian.Uint32(h[:])
	if n < 1 || n > uint32(max) {
		return 0, nil, fmt.Errorf("a message of %d bytes", n)
	}
	b := make([]byte, n)
	if _, err := io.ReadFull(r, b); err != nil {
		return 0, nil, err
	}
	return b[0], b[1:], nil
}

// msgReader reads a payload; any read past its end sets bad.
type msgReader struct {
	b   []byte
	bad bool
}

var errShort = errors.New("a message too short for its fields")

func (r *msgReader) take(n int) []byte {
	if n < 0 || len(r.b) < n {
		r.bad = true
		r.b = nil
		return make([]byte, n&0xFFFF)
	}
	p := r.b[:n]
	r.b = r.b[n:]
	return p
}
func (r *msgReader) u8() int     { return int(r.take(1)[0]) }
func (r *msgReader) u16() int    { return int(binary.BigEndian.Uint16(r.take(2))) }
func (r *msgReader) s16() int    { return int(int16(binary.BigEndian.Uint16(r.take(2)))) }
func (r *msgReader) u32() uint32 { return binary.BigEndian.Uint32(r.take(4)) }
func (r *msgReader) text() string {
	n := r.u16()
	if n > maxText {
		r.bad = true
		return ""
	}
	return string(r.take(n))
}
func (r *msgReader) err() error {
	if r.bad {
		return errShort
	}
	return nil
}
