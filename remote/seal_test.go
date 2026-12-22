// SPDX-License-Identifier: GPL-2.0-only
package main

import (
	"bytes"
	"encoding/hex"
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
	a := &sealer{key: sealKey("token", 'S', nonce)}
	b := &sealer{key: sealKey("token", 'S', nonce)}
	c := &sealer{key: sealKey("token", 'C', nonce)}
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
