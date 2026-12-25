// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: the seal of the link (DESIGN D124, docs/d124-remote-full.md section 8): ChaCha20-Poly1305 as RFC 8439
// defines it, keyed per direction from the token both sides share, S_HELLO's fresh nonce and C_HELLO's. Written here because Go's
// standard library has no ChaCha20-Poly1305 (it is in golang.org/x/crypto, a module from the network); checked against
// RFC 8439's vectors in seal_test.go.
package main

import (
	"crypto/hmac"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/binary"
	"errors"
	"math/bits"
)

// the seal's levels (C_HELLO's flags, S_WELCOME's flags)
const (
	cfD124       = 16  // C_HELLO: the client knows D124's messages
	cfSealPriv   = 256 // C_HELLO: seal everything but the pixels and the sound
	cfSealAll    = 512 // C_HELLO: seal everything
	shSeals      = 2   // S_HELLO: this server seals
	shSound      = 4   // S_HELLO: this server has sound
	swSealPriv   = 1   // S_WELCOME
	swSealAll    = 2   // S_WELCOME
	swD124       = 4   // S_WELCOME: D124's messages on
	sealedBit    = 0x80
	sealTagBytes = 16
)

// sealKey: HMAC-SHA256(token, "zenith-render seal " dir || nonce || cnonce), dir 'C' (what the client sends) or 'S';
// nonce is S_HELLO's, cnonce C_HELLO's (protocol 2). With the server's nonce alone (protocol 1) someone who had
// recorded a session could answer the viewer with the recorded S_HELLO: the viewer then sealed what was typed with
// the recorded session's keys and counts, one key stream for two texts (audit 2026-12-24 userland-05).
func sealKey(token string, dir byte, nonce, cnonce []byte) [32]byte {
	m := hmac.New(sha256.New, []byte(token))
	m.Write([]byte("zenith-render seal "))
	m.Write([]byte{dir})
	m.Write(nonce)
	m.Write(cnonce)
	var k [32]byte
	copy(k[:], m.Sum(nil))
	return k
}

func rotl(v uint32, n int) uint32 { return bits.RotateLeft32(v, n) }

func quarter(s *[16]uint32, a, b, c, d int) {
	s[a] += s[b]
	s[d] = rotl(s[d]^s[a], 16)
	s[c] += s[d]
	s[b] = rotl(s[b]^s[c], 12)
	s[a] += s[b]
	s[d] = rotl(s[d]^s[a], 8)
	s[c] += s[d]
	s[b] = rotl(s[b]^s[c], 7)
}

// chachaBlock: one 64-byte block of ChaCha20 (RFC 8439 2.3)
func chachaBlock(key *[32]byte, counter uint32, nonce *[12]byte, out *[64]byte) {
	var s, w [16]uint32
	s[0], s[1], s[2], s[3] = 0x61707865, 0x3320646e, 0x79622d32, 0x6b206574
	for i := 0; i < 8; i++ {
		s[4+i] = binary.LittleEndian.Uint32(key[i*4:])
	}
	s[12] = counter
	for i := 0; i < 3; i++ {
		s[13+i] = binary.LittleEndian.Uint32(nonce[i*4:])
	}
	w = s
	for i := 0; i < 10; i++ {
		quarter(&w, 0, 4, 8, 12)
		quarter(&w, 1, 5, 9, 13)
		quarter(&w, 2, 6, 10, 14)
		quarter(&w, 3, 7, 11, 15)
		quarter(&w, 0, 5, 10, 15)
		quarter(&w, 1, 6, 11, 12)
		quarter(&w, 2, 7, 8, 13)
		quarter(&w, 3, 4, 9, 14)
	}
	for i := 0; i < 16; i++ {
		binary.LittleEndian.PutUint32(out[i*4:], w[i]+s[i])
	}
}

// chachaXOR: dst = src XOR ChaCha20's stream from block counter (RFC 8439 2.4)
func chachaXOR(key *[32]byte, counter uint32, nonce *[12]byte, dst, src []byte) {
	var blk [64]byte
	for o := 0; o < len(src); o += 64 {
		chachaBlock(key, counter, nonce, &blk)
		counter++
		n := min(64, len(src)-o)
		for i := 0; i < n; i++ {
			dst[o+i] = src[o+i] ^ blk[i]
		}
	}
}

// poly1305: the one-time authenticator (RFC 8439 2.5), 26-bit limbs
func poly1305(key *[32]byte, msg []byte) [16]byte {
	r0 := binary.LittleEndian.Uint32(key[0:]) & 0x3ffffff
	r1 := (binary.LittleEndian.Uint32(key[3:]) >> 2) & 0x3ffff03
	r2 := (binary.LittleEndian.Uint32(key[6:]) >> 4) & 0x3ffc0ff
	r3 := (binary.LittleEndian.Uint32(key[9:]) >> 6) & 0x3f03fff
	r4 := (binary.LittleEndian.Uint32(key[12:]) >> 8) & 0x00fffff
	s1, s2, s3, s4 := r1*5, r2*5, r3*5, r4*5
	var h0, h1, h2, h3, h4 uint32
	for len(msg) > 0 {
		var b [17]byte
		n := copy(b[:16], msg)
		msg = msg[n:]
		b[n] = 1
		h0 += binary.LittleEndian.Uint32(b[0:]) & 0x3ffffff
		h1 += (binary.LittleEndian.Uint32(b[3:]) >> 2) & 0x3ffffff
		h2 += (binary.LittleEndian.Uint32(b[6:]) >> 4) & 0x3ffffff
		h3 += (binary.LittleEndian.Uint32(b[9:]) >> 6) & 0x3ffffff
		h4 += binary.LittleEndian.Uint32(b[12:]) >> 8
		if n == 16 {
			h4 += uint32(b[16]) << 24
		}
		d0 := uint64(h0)*uint64(r0) + uint64(h1)*uint64(s4) + uint64(h2)*uint64(s3) + uint64(h3)*uint64(s2) + uint64(h4)*uint64(s1)
		d1 := uint64(h0)*uint64(r1) + uint64(h1)*uint64(r0) + uint64(h2)*uint64(s4) + uint64(h3)*uint64(s3) + uint64(h4)*uint64(s2)
		d2 := uint64(h0)*uint64(r2) + uint64(h1)*uint64(r1) + uint64(h2)*uint64(r0) + uint64(h3)*uint64(s4) + uint64(h4)*uint64(s3)
		d3 := uint64(h0)*uint64(r3) + uint64(h1)*uint64(r2) + uint64(h2)*uint64(r1) + uint64(h3)*uint64(r0) + uint64(h4)*uint64(s4)
		d4 := uint64(h0)*uint64(r4) + uint64(h1)*uint64(r3) + uint64(h2)*uint64(r2) + uint64(h3)*uint64(r1) + uint64(h4)*uint64(r0)
		c := d0 >> 26
		h0 = uint32(d0) & 0x3ffffff
		d1 += c
		c = d1 >> 26
		h1 = uint32(d1) & 0x3ffffff
		d2 += c
		c = d2 >> 26
		h2 = uint32(d2) & 0x3ffffff
		d3 += c
		c = d3 >> 26
		h3 = uint32(d3) & 0x3ffffff
		d4 += c
		c = d4 >> 26
		h4 = uint32(d4) & 0x3ffffff
		h0 += uint32(c) * 5
		h1 += h0 >> 26
		h0 &= 0x3ffffff
	}
	// full carry, then h - p if h >= p
	c := h1 >> 26
	h1 &= 0x3ffffff
	h2 += c
	c = h2 >> 26
	h2 &= 0x3ffffff
	h3 += c
	c = h3 >> 26
	h3 &= 0x3ffffff
	h4 += c
	c = h4 >> 26
	h4 &= 0x3ffffff
	h0 += c * 5
	c = h0 >> 26
	h0 &= 0x3ffffff
	h1 += c
	g0 := h0 + 5
	c = g0 >> 26
	g0 &= 0x3ffffff
	g1 := h1 + c
	c = g1 >> 26
	g1 &= 0x3ffffff
	g2 := h2 + c
	c = g2 >> 26
	g2 &= 0x3ffffff
	g3 := h3 + c
	c = g3 >> 26
	g3 &= 0x3ffffff
	g4 := h4 + c - (1 << 26)
	mask := (g4 >> 31) - 1 // all ones when h >= p
	g0 &= mask
	g1 &= mask
	g2 &= mask
	g3 &= mask
	g4 &= mask
	mask = ^mask
	h0 = h0&mask | g0
	h1 = h1&mask | g1
	h2 = h2&mask | g2
	h3 = h3&mask | g3
	h4 = h4&mask | g4
	h0 = h0 | h1<<26
	h1 = h1>>6 | h2<<20
	h2 = h2>>12 | h3<<14
	h3 = h3>>18 | h4<<8
	f := uint64(h0) + uint64(binary.LittleEndian.Uint32(key[16:]))
	h0 = uint32(f)
	f = uint64(h1) + uint64(binary.LittleEndian.Uint32(key[20:])) + f>>32
	h1 = uint32(f)
	f = uint64(h2) + uint64(binary.LittleEndian.Uint32(key[24:])) + f>>32
	h2 = uint32(f)
	f = uint64(h3) + uint64(binary.LittleEndian.Uint32(key[28:])) + f>>32
	h3 = uint32(f)
	var tag [16]byte
	binary.LittleEndian.PutUint32(tag[0:], h0)
	binary.LittleEndian.PutUint32(tag[4:], h1)
	binary.LittleEndian.PutUint32(tag[8:], h2)
	binary.LittleEndian.PutUint32(tag[12:], h3)
	return tag
}

// aeadTag: RFC 8439 2.8's MAC over aad, the cipher text and their lengths
func aeadTag(key *[32]byte, nonce *[12]byte, aad, ct []byte) [16]byte {
	var blk [64]byte
	chachaBlock(key, 0, nonce, &blk)
	var pk [32]byte
	copy(pk[:], blk[:32])
	pad := func(b []byte) []byte {
		if r := len(b) % 16; r != 0 {
			return append(b, make([]byte, 16-r)...)
		}
		return b
	}
	m := pad(append([]byte{}, aad...))
	m = pad(append(m, ct...))
	var l [16]byte
	binary.LittleEndian.PutUint64(l[0:], uint64(len(aad)))
	binary.LittleEndian.PutUint64(l[8:], uint64(len(ct)))
	m = append(m, l[:]...)
	return poly1305(&pk, m)
}

// aeadSeal: the cipher text of plain with its tag after it
func aeadSeal(key *[32]byte, nonce *[12]byte, aad, plain []byte) []byte {
	out := make([]byte, len(plain)+sealTagBytes)
	chachaXOR(key, 1, nonce, out, plain)
	t := aeadTag(key, nonce, aad, out[:len(plain)])
	copy(out[len(plain):], t[:])
	return out
}

var errSeal = errors.New("a sealed message did not open (a wrong key, a changed byte or one out of step)")

// aeadOpen: the plain text, or errSeal
func aeadOpen(key *[32]byte, nonce *[12]byte, aad, sealed []byte) ([]byte, error) {
	if len(sealed) < sealTagBytes {
		return nil, errSeal
	}
	ct := sealed[:len(sealed)-sealTagBytes]
	t := aeadTag(key, nonce, aad, ct)
	if subtle.ConstantTimeCompare(t[:], sealed[len(ct):]) != 1 {
		return nil, errSeal
	}
	out := make([]byte, len(ct))
	chachaXOR(key, 1, nonce, out, ct)
	return out, nil
}

// sealer: one direction's key and count of sealed messages
type sealer struct {
	key   [32]byte
	count uint64
}

func (s *sealer) nonce() [12]byte {
	var n [12]byte
	binary.BigEndian.PutUint64(n[4:], s.count)
	return n
}

// seal turns a whole message (length, type, payload) into its sealed form
func (s *sealer) seal(msg []byte) []byte {
	n := s.nonce()
	s.count++
	plain := msg[5:]
	h := make([]byte, 5, 5+len(plain)+sealTagBytes)
	binary.BigEndian.PutUint32(h, uint32(1+len(plain)+sealTagBytes))
	h[4] = msg[4] | sealedBit
	return append(h, aeadSeal(&s.key, &n, h[:5], plain)...)
}

// open: a sealed message's payload (t has its top bit set; p is what followed the type byte)
func (s *sealer) open(t byte, p []byte) ([]byte, error) {
	var h [5]byte
	binary.BigEndian.PutUint32(h[:], uint32(1+len(p)))
	h[4] = t
	n := s.nonce()
	out, err := aeadOpen(&s.key, &n, h[:], p)
	if err != nil {
		return nil, err
	}
	s.count++
	return out, nil
}

// sealedType: must a message of this type go sealed at this level (swSealPriv / swSealAll)?
func sealedType(level int, t byte) bool {
	if level&swSealAll != 0 {
		return true
	}
	if level&swSealPriv == 0 {
		return false
	}
	switch t {
	case S_FRAME, S_FILL, S_COPY, S_PIXELS, S_END, S_AUDIO, S_DLDATA, C_UPDATA:
		return false // (the bulk: a file's bytes sealed would run at the 68020's 10-20 KB/s; their names are sealed)
	}
	return true
}
