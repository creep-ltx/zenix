// SPDX-License-Identifier: GPL-2.0-only
// D118 (Zenix patch 0040): what the fast paths for array walks and Math calls must not change, run by
// tools/browser-host-test.sh with QuickJS on the PC. qjs-fast.expect is QuickJS-ng's output before the patch, which is
// node's (print() as console.log) but for two lines where QuickJS already differed from V8: "assign order" (an
// undefined or null object's key made a property key before the TypeError) and "toPrimitive count" (3 in V8)
// semantics of for-of / destructuring / Math fast paths; compared with node
var out = [];
function p() { out.push(Array.prototype.map.call(arguments, String).join(' ')); }
// basic destructuring
{ const [a, b, c] = [1, 2, 3]; p('basic', a, b, c); }
{ const [a, , c] = [1, 2, 3]; p('skip', a, c); }
{ const [a, ...r] = [1, 2, 3, 4]; p('rest', a, r); }
{ const [a, b = 9, c = 8] = [1]; p('defaults', a, b, c); }
{ const [[x, y], [z]] = [[1, 2], [3]]; p('nested', x, y, z); }
{ const [a, b] = [1, , 3]; p('hole', a, b); }
{ let a = [1, 2]; a.length = 4; const [x, y, z, w] = a; p('longer length', x, y, z, w); }
{ const [a, b] = 'hi'; p('string', a, b); }
{ const [a, b] = new Set([5, 6]); p('set', a, b); }
{ const [a, b] = new Uint8Array([7, 8]); p('typed', a, b); }
// for-of
{ let s = 0; for (const x of [1, 2, 3]) s += x; p('forof', s); }
{ let s = []; const a = [1, 2, 3]; for (const x of a) { s.push(x); if (x === 1) a.push(4); } p('grow', s); }
{ let s = []; const a = [1, 2, 3, 4]; for (const x of a) { s.push(x); a.length = 2; } p('shrink', s); }
{ let s = []; for (const x of [1, 2, 3]) { if (x === 2) break; s.push(x); } p('break', s); }
{ let s = []; try { for (const x of [1, 2, 3]) { if (x === 2) throw new Error('boom'); s.push(x); } } catch (e) { s.push(e.message); } p('throw', s); }
{ function f() { for (const x of [1, 2, 3]) if (x === 2) return x * 10; } p('return', f()); }
{ let s = []; outer: for (const x of [1, 2]) for (const y of [3, 4]) { if (y === 4) continue outer; s.push(x + ':' + y); } p('labels', s); }
{ function* g() { for (const x of [1, 2, 3]) yield x; } p('gen', [...g()]); }
{ function* g() { yield* [1, 2]; yield* [3]; } p('yield*', [...g()]); }
{ let s = []; const a = [1, 2]; a[Symbol.iterator] = function* () { yield 'own'; }; for (const x of a) s.push(x); p('own iterator', s); }
{ let s = []; class A extends Array {} const a = A.from([1, 2]); for (const x of a) s.push(x); p('subclass', s); }
{ let s = []; const a = [1, 2, 3]; Object.defineProperty(a, 1, { get() { return 'g'; } }); for (const x of a) s.push(x); p('getter elem', s); }
// Iterator.prototype.return observed on early exit
{
  let closed = 0;
  const IP = Object.getPrototypeOf(Object.getPrototypeOf([][Symbol.iterator]()));
  IP.return = function () { closed++; return {}; };
  for (const x of [1, 2, 3]) break;
  const [a] = [1, 2, 3];
  delete IP.return;
  for (const x of [1, 2, 3]) break;
  p('return observed', closed, a);
}
// next replaced
{
  const AIP = Object.getPrototypeOf([][Symbol.iterator]());
  const nx = AIP.next;
  AIP.next = function () { const r = nx.call(this); if (!r.done) r.value = r.value * 100; return r; };
  const [a, b] = [1, 2];
  let s = 0; for (const x of [1, 2]) s += x;
  AIP.next = nx;
  const [c] = [3];
  p('next replaced', a, b, s, c);
}
// Array.prototype[Symbol.iterator] replaced
{
  const v = Array.prototype[Symbol.iterator];
  Array.prototype[Symbol.iterator] = function* () { yield 'X'; };
  const [a, b] = [1, 2];
  Array.prototype[Symbol.iterator] = v;
  const [c] = [3];
  p('values replaced', a, b, c);
}
// arguments, nested functions with destructuring of call results
{ function f() { const [a, b] = arguments; return a + b; } p('arguments', f(2, 3)); }
{ function hue(i) { const [r, g, b] = [[1, 0, 0], [0, 1, 0]][i]; return r * 4 + g * 2 + b; } p('hue', hue(0), hue(1)); }
{ let t; try { const [a] = null; } catch (e) { t = e.constructor.name; } p('null', t); }
{ let t; try { const [a] = 5; } catch (e) { t = e.constructor.name; } p('number', t); }
// let/const updated in place (inc_loc, dec_loc, add_loc, put_loc_check for them): values and the TDZ
{ let s = 0; for (let k = 0; k < 5; k++) s += k; let d = 10; d--; --d; ++d; let e = 1; e += 2; e += 'x'; let f = 2147483647; f++; let g = 1.5; g++; g += 2; p('let updates', s, d, e, f, g); }
{ const fs = []; for (let k = 0; k < 3; k++) fs.push(() => k); p('closures per step', fs.map((f) => f())); }
{ let r = []; for (const fn of [() => { k++; let k = 0; }, () => { k--; let k = 0; }, () => { k += 2; let k = 0; },
    () => { k = 5; let k = 0; }, () => { ++k; let k = 0; }, () => { k = k + 1; const k = 0; }]) {
    try { fn(); r.push('none'); } catch (e) { r.push(e.constructor.name); } } p('tdz', r); }
{ let r; switch (1) { case 0: let z = 1; break; case 1: try { z++; r = 'none'; } catch (e) { r = e.constructor.name; } } p('tdz switch', r); }
{ let a = 0; a = a + 1; a = 7; let b = { v: 1 }; b = null; p('assign', a, b); }
{ let c = 1; try { const q = 1; q++; } catch (e) { c = e.constructor.name; } p('const ++', c); }
// obj[key] = val: the order of val, obj and key, keys that are numbers as floats
{
  const log = [];
  const key = { toString() { log.push('key'); return 'k'; } };
  function val() { log.push('val'); return 1; }
  let o = null;
  try { o[key] = val(); } catch (e) { log.push(e.constructor.name); }
  o = {};
  o[key] = val();
  let u;
  try { u[key] = val(); } catch (e) { log.push(e.constructor.name); }
  p('assign order', log, o.k);
}
{
  const a = [], t = new Uint8Array(4), o = {};
  a[2.0] = 'two'; a[1.5] = 'x'; a[-0] = 'zero'; a[NaN] = 'nan'; a[1e21] = 'big';
  t[1.0] = 7; t[2.5] = 9; t[-0] = 3;
  o[3.0] = 'a'; o[0.1 + 0.2] = 'b';
  const s = Symbol('s'); o[s] = 'sym';
  let w = 0; const sv = { set q(v) { w = v; } }; sv['q'] = 4;
  const keys = Object.keys(a).join(',') + ' | ' + Object.keys(o).join(',');
  p('number keys', keys, a[2], a['1.5'], a[0], t.join(','), o['0.30000000000000004'], o[s], w);
}
{ const px = new Uint32Array(8); let y = 1.0; for (let x = 0; x < 4; x++) px[y * 4 + x] = 0xff000000 + x; p('float index', px.join(',')); }
{ let c = 0; const o = { get [Symbol.toPrimitive]() { c++; return () => 'z'; } }; const r = {}; r[o] = 1; r[o] += 1; p('toPrimitive count', c, r.z); }
// Math
p('round', Math.round(2.5), Math.round(-2.5), Math.round(-0.4), 1 / Math.round(-0.4), Math.round(3), Math.round(NaN));
p('floor', Math.floor(-1.5), Math.floor(7), Math.ceil(1.2), Math.trunc(-1.7), Math.abs(-3), Math.abs(-2.5));
p('minmax', Math.min(), Math.max(), Math.min(3, 1, 2), Math.max(1.5, 2), Math.max(NaN, 1), Math.min(-0, 0), 1 / Math.min(-0, 0), 1 / Math.max(-0, 0));
p('minmax coercion', Math.max('7', 3), Math.min({ valueOf() { return -1; } }, 5));
p('pow', Math.pow(2, 10), Math.pow(2, 0.5), Math.atan2(1, 1), Math.sin(0), Math.sqrt(16), Math.hypot(3, 4));
p('called otherwise', [1.4, 2.6].map(Math.round), Math.max.apply(null, [1, 5, 2]), Math.round.call(null, 4.5));
p('no arg', Math.round(), Math.sin());
{ const m = Math.round; p('alias', m(1.5)); }
{ let r; try { Math.round(Symbol()); } catch (e) { r = e.constructor.name; } p('symbol', r); }
print(out.join('\n'));
