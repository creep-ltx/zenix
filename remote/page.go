// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: what the server asks the page itself (script.callFunction): the scroll place and the page's size,
// the title, the links and the text fields in the view (docs/d119-remote-render.md 5.3 S_LINKS, S_FIELDS), and a
// field's value set as a user's typing would set it (the input and change events, so a page's own scripts see it).
package main

// The text cursor's place, [x, y, height, colour] in the view's CSS pixels, or null: Firefox leaves it out of a
// screenshot, so the server draws it (partner 2026-12-25: a field clicked showed no sign that it takes keys). A field's
// is found by asking which character is at a point, halving: the page is not touched. A selection has no cursor.
const jsCaret = `function() {
  let doc = document, el = doc.activeElement, ox = 0, oy = 0;
  for (;;) {
    if (el && el.shadowRoot && el.shadowRoot.activeElement) { el = el.shadowRoot.activeElement; continue; }
    let d = null;
    if (el && (el.tagName === 'IFRAME' || el.tagName === 'FRAME')) { try { d = el.contentDocument; } catch (e) { } }
    if (!d) break;
    const r = el.getBoundingClientRect(); ox += r.left + el.clientLeft; oy += r.top + el.clientTop;
    doc = d; el = d.activeElement;
  }
  if (!el) return null;
  const win = doc.defaultView, st = win.getComputedStyle(el);
  const col = !st.caretColor || st.caretColor === 'auto' ? st.color : st.caretColor;
  const put = (x, y, h) => [x + ox, y + oy, h, col];
  const fs = parseFloat(st.fontSize) || 13;
  if (el.tagName === 'INPUT' || el.tagName === 'TEXTAREA') {
    const area = el.tagName === 'TEXTAREA', v = String(el.value);
    if (!area && !/^(text|search|email|url|tel|number|password)$/.test(el.type)) return null;
    if (el.readOnly || el.disabled) return null;
    let at = el.selectionStart;
    if (at === null) at = v.length; else if (at !== el.selectionEnd) return null;
    const r = el.getBoundingClientRect(), n = k => parseFloat(st[k]) || 0;
    const x0 = r.left + n('borderLeftWidth') + n('paddingLeft'), x1 = r.right - n('borderRightWidth') - n('paddingRight');
    const y0 = r.top + n('borderTopWidth') + n('paddingTop'), y1 = r.bottom - n('borderBottomWidth') - n('paddingBottom');
    const lh = Math.min(parseFloat(st.lineHeight) || fs * 1.2, fs * 1.5), h = fs * 1.2;
    if (!v) {
      const al = st.textAlign, rtl = st.direction === 'rtl';
      const x = al === 'center' ? (x0 + x1) / 2 : al === 'right' || (al === 'start' && rtl) || (al === 'end' && !rtl) ? x1 - 1 : x0;
      return put(x, area ? y0 + (lh - h) / 2 : (y0 + y1 - h) / 2, h);
    }
    const off = (x, y) => { const c = doc.caretPositionFromPoint(x, y); return c ? c.offset : -1; };
    const row = parseFloat(st.lineHeight) || fs * 1.2;
    let y = (y0 + y1) / 2;
    if (area) {                        // the first row in view whose end is at the cursor or after it
      y = y0 - el.scrollTop % row + row / 2;
      while (y < y0) y += row;
      while (y < y1 && off(x1 - 1, y) < at) y += row;
      if (y >= y1 || off(x0, y) > at) return null;
    }
    let lo = x0, hi = x1;              // the leftmost place that is at the cursor's character or after it
    if (off(hi - 0.5, y) < at) return null;
    if (off(lo, y) >= at) hi = lo;
    for (let i = 0; i < 12 && hi - lo > 0.3; i++) { const m = (lo + hi) / 2; if (off(m, y) >= at) hi = m; else lo = m; }
    // (a character's right half counts as after it: half its width on)
    if (hi > x0 && at > 0) {
      let a = x0, b = hi - 0.5;
      if (off(a, y) >= at - 1) b = a;
      for (let i = 0; i < 12 && b - a > 0.3; i++) { const m = (a + b) / 2; if (off(m, y) >= at - 1) b = m; else a = m; }
      const g = win.document.createElement('canvas').getContext('2d');
      g.font = st.font || st.fontSize + ' ' + st.fontFamily;
      const c = el.type === 'password' ? '\u25cf' : v[at - 1];
      hi = Math.min(x1 - 1, hi + Math.min(g.measureText(c).width / 2, Math.max(hi - b, 1)));
    }
    return put(hi, y - h / 2, h);
  }
  if (!el.isContentEditable && doc.designMode !== 'on') return null;
  const sel = win.getSelection();
  if (!sel || !sel.rangeCount || !sel.isCollapsed) return null;
  const q = sel.getRangeAt(0).getClientRects()[0];
  if (q && q.height) return put(q.left, q.top, q.height);
  const e = sel.anchorNode && (sel.anchorNode.nodeType === 1 ? sel.anchorNode : sel.anchorNode.parentElement) || el;
  const r = e.getBoundingClientRect(), es = win.getComputedStyle(e);
  return put(r.left + (parseFloat(es.paddingLeft) || 0), r.top + (parseFloat(es.paddingTop) || 0), fs * 1.2);
}`

const jsState = `function(maxLinks, maxFields) {
  const vw = innerWidth, vh = innerHeight, de = document.documentElement, b = document.body;
  const o = { sx: scrollX, sy: scrollY,
    pw: Math.max(de ? de.scrollWidth : 0, b ? b.scrollWidth : 0, vw),
    ph: Math.max(de ? de.scrollHeight : 0, b ? b.scrollHeight : 0, vh),
    title: document.title || '', url: location.href,
    back: (window.navigation && 'canGoBack' in navigation) ? navigation.canGoBack : history.length > 1,
    fwd: (window.navigation && 'canGoForward' in navigation) ? navigation.canGoForward : false,
    links: [], fields: [] };
  const vis = r => r.width >= 1 && r.height >= 1 && r.bottom > 0 && r.right > 0 && r.top < vh && r.left < vw;
  for (const a of document.querySelectorAll('a[href], area[href]')) {
    if (o.links.length >= maxLinks) break;
    const href = a.href; if (!href || href.startsWith('javascript:')) continue;
    for (const r of a.getClientRects()) {
      if (!vis(r)) continue;
      o.links.push([Math.round(r.left), Math.round(r.top), Math.round(r.width), Math.round(r.height), String(href)]);
      if (o.links.length >= maxLinks) break;
    }
  }
  if (!window.__zwrIds) { window.__zwrIds = new WeakMap(); window.__zwrNext = 1; }
  window.__zwrEl = new Map();
  const kinds = { '': 1, text: 1, password: 2, search: 3, email: 4, url: 5, tel: 1, number: 6 };
  for (const el of document.querySelectorAll('input, textarea')) {
    if (o.fields.length >= maxFields) break;
    let k = 7;
    if (el.tagName === 'INPUT') { const t = (el.getAttribute('type') || '').toLowerCase(); if (!(t in kinds)) continue; k = kinds[t]; }
    const r = el.getBoundingClientRect(); if (!vis(r)) continue;
    const st = getComputedStyle(el); if (st.visibility === 'hidden' || st.display === 'none') continue;
    let id = window.__zwrIds.get(el); if (!id) { id = window.__zwrNext++; if (window.__zwrNext > 65535) window.__zwrNext = 1; window.__zwrIds.set(el, id); }
    window.__zwrEl.set(id, el);
    o.fields.push({ id, x: Math.round(r.left), y: Math.round(r.top), w: Math.round(r.width), h: Math.round(r.height), k,
      f: el === document.activeElement, ro: el.readOnly || el.disabled, max: el.maxLength > 0 ? el.maxLength : 0,
      fs: parseFloat(st.fontSize) || 13, fg: st.color, bg: st.backgroundColor,
      pl: parseFloat(st.paddingLeft) + parseFloat(st.borderLeftWidth) || 0,
      v: k === 2 ? '' : String(el.value).slice(0, 4000) });
  }
  try { o.caret = (` + jsCaret + `)(); } catch (e) { }
  return JSON.stringify(o);
}`

const jsSetField = `function(id, value, enter) {
  const el = window.__zwrEl && window.__zwrEl.get(id);
  if (!el) return 'gone';
  el.focus();
  const proto = el.tagName === 'TEXTAREA' ? HTMLTextAreaElement.prototype : HTMLInputElement.prototype;
  const d = Object.getOwnPropertyDescriptor(proto, 'value');
  if (d && d.set) d.set.call(el, value); else el.value = value;
  el.dispatchEvent(new InputEvent('input', { bubbles: true, inputType: 'insertText', data: value }));
  el.dispatchEvent(new Event('change', { bubbles: true }));
  return 'ok';
}`

const jsStop = `function() { window.stop(); return 'ok'; }`

type pageState struct {
	SX, SY float64
	PW, PH float64
	Title  string
	URL    string
	Back   bool
	Fwd    bool
	Links  [][]any
	Fields []pageField
	Caret  []any // x, y, height, colour (jsCaret), or none
}

type pageField struct {
	ID  int     `json:"id"`
	X   float64 `json:"x"`
	Y   float64 `json:"y"`
	W   float64 `json:"w"`
	H   float64 `json:"h"`
	K   int     `json:"k"`
	F   bool    `json:"f"`
	RO  bool    `json:"ro"`
	Max int     `json:"max"`
	FS  float64 `json:"fs"`
	FG  string  `json:"fg"`
	BG  string  `json:"bg"`
	PL  float64 `json:"pl"`
	V   string  `json:"v"`
}
