// SPDX-License-Identifier: GPL-2.0-only
// zenith-render: what the server asks the page itself (script.callFunction): the scroll place and the page's size,
// the title, the links and the text fields in the view (docs/d119-remote-render.md 5.3 S_LINKS, S_FIELDS), and a
// field's value set as a user's typing would set it (the input and change events, so a page's own scripts see it).
package main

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
