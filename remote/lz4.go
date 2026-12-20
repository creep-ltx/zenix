// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: S_PIXELS coding 2, the LZ4 block format (docs/d119-remote-render.md section 6): a token (literals
// in its high 4 bits, the match's length less 4 in the low 4, each 15 followed by bytes of 255 and a last one), the
// literals, the match's offset (2 bytes, low byte first, 1-65535 back), and so on; the last sequence is literals only.
// A greedy coder over one band (at most 65,536 bytes: every offset fits); written from the format's public
// description, not from LZ4's code. The test client's decoder is unlz4.
package main

func lz4Block(src []byte) []byte {
	n := len(src)
	out := make([]byte, 0, n/2+16)
	var table [1 << 14]int32 // position + 1 of the last 4 bytes with this hash
	hash := func(i int) uint32 {
		v := uint32(src[i]) | uint32(src[i+1])<<8 | uint32(src[i+2])<<16 | uint32(src[i+3])<<24
		return (v * 2654435761) >> 18
	}
	lit := 0 // first literal not yet written
	emit := func(litEnd, mlen, off int) {
		ll := litEnd - lit
		tok := byte(0)
		if ll >= 15 {
			tok = 15 << 4
		} else {
			tok = byte(ll) << 4
		}
		if mlen > 0 {
			if mlen-4 >= 15 {
				tok |= 15
			} else {
				tok |= byte(mlen - 4)
			}
		}
		out = append(out, tok)
		if ll >= 15 {
			r := ll - 15
			for r >= 255 {
				out = append(out, 255)
				r -= 255
			}
			out = append(out, byte(r))
		}
		out = append(out, src[lit:litEnd]...)
		if mlen > 0 {
			out = append(out, byte(off), byte(off>>8))
			if mlen-4 >= 15 {
				r := mlen - 4 - 15
				for r >= 255 {
					out = append(out, 255)
					r -= 255
				}
				out = append(out, byte(r))
			}
		}
	}
	i := 0
	for n >= 13 && i <= n-13 {
		h := hash(i)
		cand := int(table[h]) - 1
		table[h] = int32(i + 1)
		if cand >= 0 && i-cand <= 65535 && src[cand] == src[i] && src[cand+1] == src[i+1] &&
			src[cand+2] == src[i+2] && src[cand+3] == src[i+3] {
			m := 4
			for i+m < n-5 && src[cand+m] == src[i+m] {
				m++
			}
			// extend backwards into the literals
			for i > lit && cand > 0 && src[i-1] == src[cand-1] {
				i--
				cand--
				m++
			}
			emit(i, m, i-cand)
			i += m
			lit = i
			if i <= n-13 {
				table[hash(i-2)] = int32(i - 1)
			}
			continue
		}
		i++
	}
	emit(n, 0, 0)
	return out
}

// unlz4 decodes a block into exactly n bytes -> ok
func unlz4(p []byte, n int) ([]byte, bool) {
	out := make([]byte, 0, n)
	i := 0
	for i < len(p) {
		tok := int(p[i])
		i++
		ll := tok >> 4
		if ll == 15 {
			for {
				if i >= len(p) {
					return out, false
				}
				b := int(p[i])
				i++
				ll += b
				if b != 255 {
					break
				}
			}
		}
		if i+ll > len(p) || len(out)+ll > n {
			return out, false
		}
		out = append(out, p[i:i+ll]...)
		i += ll
		if i == len(p) {
			break
		}
		if i+2 > len(p) {
			return out, false
		}
		off := int(p[i]) | int(p[i+1])<<8
		i += 2
		ml := tok&15 + 4
		if tok&15 == 15 {
			for {
				if i >= len(p) {
					return out, false
				}
				b := int(p[i])
				i++
				ml += b
				if b != 255 {
					break
				}
			}
		}
		if off == 0 || off > len(out) || len(out)+ml > n {
			return out, false
		}
		s := len(out) - off
		for k := 0; k < ml; k++ {
			out = append(out, out[s+k])
		}
	}
	return out, len(out) == n
}
