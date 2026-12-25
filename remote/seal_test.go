// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"math"
	mrand "math/rand"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func unhex(t *testing.T, s string) []byte {
	b, err := hex.DecodeString(s)
	if err != nil {
		t.Fatal(err)
	}
	return b
}

// RFC 8439 2.5.2 (Poly1305) and 2.8.2 (the AEAD)
func TestSealRFC8439(t *testing.T) {
	var pk [32]byte
	copy(pk[:], unhex(t, "85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b"))
	tag := poly1305(&pk, []byte("Cryptographic Forum Research Group"))
	if hex.EncodeToString(tag[:]) != "a8061dc1305136c6c22b8baf0c0127a9" {
		t.Fatalf("poly1305: %x", tag)
	}
	var key [32]byte
	copy(key[:], unhex(t, "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f"))
	var nonce [12]byte
	copy(nonce[:], unhex(t, "070000004041424344454647"))
	aad := unhex(t, "50515253c0c1c2c3c4c5c6c7")
	plain := []byte("Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.")
	out := aeadSeal(&key, &nonce, aad, plain)
	want := "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b6116" +
		"1ae10b594f09e26a7e902ecbd0600691"
	if hex.EncodeToString(out) != want {
		t.Fatalf("aead:\n%x\nwant\n%s", out, want)
	}
	back, err := aeadOpen(&key, &nonce, aad, out)
	if err != nil || !bytes.Equal(back, plain) {
		t.Fatalf("open: %v", err)
	}
	out[3] ^= 1
	if _, err := aeadOpen(&key, &nonce, aad, out); err == nil {
		t.Fatal("a changed byte opened")
	}
}

// a message sealed one way opens the other way, in step; out of step or with the other direction's key it does not
func TestSealMessages(t *testing.T) {
	nonce := []byte("0123456789abcdef")
	cn := []byte("fedcba9876543210")
	a := &sealer{key: sealKey("token", 'S', nonce, cn)}
	b := &sealer{key: sealKey("token", 'S', nonce, cn)}
	c := &sealer{key: sealKey("token", 'C', nonce, cn)}
	for i := 0; i < 3; i++ {
		m := newMsg(S_STATE)
		m.u8(i)
		m.text("https://example.com/")
		plain := m.done()
		s := a.seal(append([]byte{}, plain...))
		if s[4] != S_STATE|sealedBit || len(s) != len(plain)+sealTagBytes {
			t.Fatalf("sealed form: type %d len %d", s[4], len(s))
		}
		if i == 1 {
			if _, err := c.open(s[4], s[5:]); err == nil {
				t.Fatal("the other direction's key opened it")
			}
		}
		p, err := b.open(s[4], s[5:])
		if err != nil || !bytes.Equal(p, plain[5:]) {
			t.Fatalf("message %d: %v", i, err)
		}
	}
	s := a.seal(newMsg(S_END).done())
	b.count++ // out of step
	if _, err := b.open(s[4], s[5:]); err == nil {
		t.Fatal("a message out of step opened")
	}
}

// A replayed S_HELLO (audit 2026-12-24 userland-05): the same token and the same server nonce, as someone who
// recorded a session can send them again, must not give the viewer the keys of the recorded session. The keys hang on
// the viewer's own nonce too, so what the recorded server sealed does not open and nothing is sealed twice with one
// key stream.
func TestSealReplayedHello(t *testing.T) {
	snonce := []byte("the-recorded-one")
	k1 := sealKey("token", 'C', snonce, []byte("viewer-nonce-001"))
	k2 := sealKey("token", 'C', snonce, []byte("viewer-nonce-002"))
	if k1 == k2 {
		t.Fatal("two connections answered with the same S_HELLO got the same client key")
	}
	if sealKey("token", 'S', snonce, []byte("viewer-nonce-001")) == sealKey("token", 'S', snonce, []byte("viewer-nonce-002")) {
		t.Fatal("... the same server key")
	}
	// the recorded server's first sealed message, sent again to the second connection: refused
	rec := &sealer{key: sealKey("token", 'S', snonce, []byte("viewer-nonce-001"))}
	now := &sealer{key: sealKey("token", 'S', snonce, []byte("viewer-nonce-002"))}
	s := rec.seal(newMsg(S_END).done())
	if _, err := now.open(s[4], s[5:]); err == nil {
		t.Fatal("a recorded sealed message opened on a new connection")
	}
	// and a client of protocol 1 is refused in words
	m := newMsg(C_HELLO)
	m.u32(magicClient)
	m.u16(1)
	if _, _, err := parseHello(&msgReader{b: m.done()[5:]}); err == nil || !strings.Contains(err.Error(), "protocol version 1") {
		t.Fatalf("a protocol 1 hello: %v", err)
	}
}

// ZWR_VECTORS=DIR also writes the seal's and ADPCM's vectors for the viewer's host test (tools/host/zrseal-test.sh):
// seal.bin: the token (u16 length, bytes), the server's nonce (16), the viewer's (16), then messages: u8 direction ('S' the server's, 'C' the
// client's), u32 the plain message's length, the plain message (length, type, payload), u32 the sealed one's length,
// the sealed message, as this side seals them; adpcm.bin: u32 n samples (stereo), the nibbles, the 8-bit samples the
// decoder gives
func TestSealVectors(t *testing.T) {
	d := os.Getenv("ZWR_VECTORS")
	if d == "" {
		t.Skip("ZWR_VECTORS not set")
	}
	tok := "a long random token of the test 0123456789"
	nonce := []byte("nonce-of-hello!!")
	cnonce := []byte("the-viewer's-own")
	sv, cv := &sealer{key: sealKey(tok, 'S', nonce, cnonce)}, &sealer{key: sealKey(tok, 'C', nonce, cnonce)}
	var out []byte
	out = binary.BigEndian.AppendUint16(out, uint16(len(tok)))
	out = append(out, tok...)
	out = append(out, nonce...)
	out = append(out, cnonce...)
	rng := mrand.New(mrand.NewSource(5))
	for i := 0; i < 40; i++ {
		dir, sl := byte('S'), sv
		if i%3 == 2 {
			dir, sl = 'C', cv
		}
		m := newMsg(byte(16 + rng.Intn(50)))
		p := make([]byte, rng.Intn(3000))
		if i < 4 {
			p = p[:i] // (empty and tiny payloads)
		}
		rng.Read(p)
		m.bytes(p)
		plain := m.done()
		sealed := sl.seal(append([]byte{}, plain...))
		out = append(out, dir)
		out = binary.BigEndian.AppendUint32(out, uint32(len(plain)))
		out = append(out, plain...)
		out = binary.BigEndian.AppendUint32(out, uint32(len(sealed)))
		out = append(out, sealed...)
	}
	if err := os.WriteFile(filepath.Join(d, "seal.bin"), out, 0o600); err != nil {
		t.Fatal(err)
	}
	// ADPCM: a sweep and noise, stereo
	n := 4410 * 2
	pcm := make([]int16, n)
	for i := range pcm {
		pcm[i] = int16(12000*math.Sin(float64(i/2)*float64(i/2)/50000)) + int16(rng.Intn(600)-300)
	}
	var st, dst [2]adpcmState
	nib := adpcmEncode(pcm, 2, &st)
	dec := adpcmDecode(nib, n, 2, &dst)
	a := binary.BigEndian.AppendUint32(nil, uint32(n))
	a = append(a, nib...)
	for _, v := range dec {
		a = append(a, byte(int8(v>>8)))
	}
	if err := os.WriteFile(filepath.Join(d, "adpcm.bin"), a, 0o600); err != nil {
		t.Fatal(err)
	}
}
