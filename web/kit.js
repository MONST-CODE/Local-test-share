// DEVSKY — web/kit.js — petits outils : éléments, icônes, dates, code coloré, QR.
// Règle : aucun texte venu d'une personne n'est jamais interprété comme du HTML.
export const h = (tag, props, ...kids) => {
  const [name, ...cls] = tag.split('.');
  const el = document.createElement(name || 'div');
  if (cls.length) el.className = cls.join(' ');
  for (const [k, v] of Object.entries(props || {})) {
    if (v == null || v === false) continue;
    if (k.startsWith('on')) el.addEventListener(k.slice(2), v);
    else if (k === 'class') el.className += ' ' + v;
    else if (k in el && typeof v !== 'string') el[k] = v;
    else el.setAttribute(k, v === true ? '' : v);
  }
  el.append(...kids.flat(3).filter(k => k != null && k !== false));
  return el;
};

const NS = 'http://www.w3.org/2000/svg';
const svg = (box, d, cls = 'i') => {
  const s = document.createElementNS(NS, 'svg'), p = document.createElementNS(NS, 'path');
  s.setAttribute('viewBox', box); s.setAttribute('class', cls); s.setAttribute('aria-hidden', 'true'); p.setAttribute('d', d); s.append(p); return s;
};
const I = {
  look: 'M12 20.5a8.5 8.5 0 1 0 0-17 8.5 8.5 0 0 0 0 17ZM12 3.5v17M12 8h7.500M12 12h8.500M12 16h7.500', bell: 'M6 16.500V11a6 6 0 0 1 12 0v5.500l1.500 2h-15l1.500-2ZM10 21h4', quiet: 'M6 16.500V11a6 6 0 0 1 9.500-4.900M18 11v5.500l1.500 2h-15l1.500-2M10 21h4M4 4l16 16',
  disk: 'M4.500 13.500h15A1.500 1.500 0 0 1 21 15v3a1.500 1.500 0 0 1-1.500 1.500h-15A1.500 1.500 0 0 1 3 18v-3a1.500 1.500 0 0 1 1.500-1.500ZM3.300 14.500 6 4.500h12l2.700 10M17 16.500v.01', user: 'M12 11.500a4 4 0 1 0 0-8 4 4 0 0 0 0 8ZM4.500 20.500a7.500 7.500 0 0 1 15 0', go: 'm9.500 5 7 7-7 7',
  chat: 'M20.5 11.5a8.5 8.5 0 0 1-12.6 7.4L3.5 20.5l1.6-4.4a8.5 8.5 0 1 1 15.4-4.6Z', code: 'm8 7-5 5 5 5m8-10 5 5-5 5M13.5 5l-3 14',
  find: 'M10.5 17a6.5 6.5 0 1 0 0-13 6.5 6.5 0 0 0 0 13ZM20 20l-4.9-4.9', plus: 'M12 5v14M5 12h14', x: 'm6 6 12 12M18 6 6 18', back: 'm14.5 5-7 7 7 7',
  phone: 'M5 4h3.5l1.8 4.6-2.2 1.5a11.5 11.5 0 0 0 5.8 5.8l1.5-2.2L20 15.500V19a1.500 1.500 0 0 1-1.600 1.500A15.500 15.500 0 0 1 3.500 5.600 1.500 1.500 0 0 1 5 4Z',
  video: 'M4.500 6.500h9a1.500 1.500 0 0 1 1.500 1.500v8a1.500 1.500 0 0 1-1.500 1.500h-9A1.500 1.500 0 0 1 3 16V8a1.500 1.500 0 0 1 1.500-1.500ZM15 10.500l6-3.500v10l-6-3.500',
  mic: 'M12 3.500a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0v-5a3 3 0 0 1 3-3ZM5.500 11.500a6.500 6.500 0 0 0 13 0M12 18v3', mute: 'M9 6.500a3 3 0 0 1 6 0v5m-1 2a3 3 0 0 1-5-2V9M5.500 11.500a6.500 6.500 0 0 0 10.500 5M18.500 11.500a6 6 0 0 1-.4 2.200M12 18v3M4 4l16 16',
  screen: 'M4.500 4.500h15A1.500 1.500 0 0 1 21 6v9a1.500 1.500 0 0 1-1.500 1.500h-15A1.500 1.500 0 0 1 3 15V6a1.500 1.500 0 0 1 1.500-1.500ZM8.500 20.500h7M12 16.500v4M12 13V8m-2.500 2.500L12 8l2.500 2.500',
  more: 'M12 5.500v.01M12 12v.01M12 18.500v.01', clip: 'm20 11.500-8 8a5 5 0 0 1-7-7l8.500-8.500a3.300 3.300 0 0 1 4.700 4.700L9.700 17.200a1.700 1.700 0 0 1-2.400-2.400l7.700-7.600', send: 'M4 12 20 4.500 15.500 20l-3.500-6.500L4 12Zm8 1.500 8-9',
  check: 'm5 12.500 4.500 4.500L19 7.500', read: 'm2.500 12.500 4 4 8-9M11 16l.5.500 9-9.500', clock: 'M12 20.500a8.500 8.500 0 1 0 0-17 8.500 8.500 0 0 0 0 17ZM12 7.500V12l3 2', file: 'M13.500 3.500H7A1.500 1.500 0 0 0 5.500 5v14A1.500 1.500 0 0 0 7 20.500h10a1.500 1.500 0 0 0 1.500-1.500V8.500l-5-5Zm0 0v5h5',
  play: 'M7.500 5v14l11-7-11-7Z', pause: 'M8.500 5.500v13M15.500 5.500v13', down: 'M12 5v14m-6-6 6 6 6-6', copy: 'M9.500 8.500h9A1.500 1.500 0 0 1 20 10v9a1.500 1.500 0 0 1-1.500 1.500h-9A1.500 1.500 0 0 1 8 19v-9a1.500 1.500 0 0 1 1.500-1.500ZM16 8.500V5a1.500 1.500 0 0 0-1.500-1.500H5.500A1.500 1.500 0 0 0 4 5v9a1.500 1.500 0 0 0 1.500 1.500H8',
  smile: 'M12 20.500a8.500 8.500 0 1 0 0-17 8.500 8.500 0 0 0 0 17ZM8.500 14a4.300 4.300 0 0 0 7 0M9 9.500v.01M15 9.500v.01', reply: 'M9.500 6 4 11.500 9.500 17M4 11.500h10a6 6 0 0 1 6 6V19', edit: 'M4.500 19.500l1-4L16 5a2.100 2.100 0 0 1 3 3L8.500 18.500l-4 1ZM14 7l3 3',
  bin: 'M4.500 7h15M9.500 7V4.500h5V7M6.500 7l1 12.500h9l1-12.500M10 11v5M14 11v5', people: 'M9 11.500a3.500 3.500 0 1 0 0-7 3.500 3.500 0 0 0 0 7ZM2.500 19.500a6.500 6.500 0 0 1 13 0M16 4.800a3.500 3.500 0 0 1 0 6.400M18 14a6.500 6.500 0 0 1 3.500 5.500', gear: 'M4 7h9m5 0h2M4 17h2m5 0h9M15.500 9.500a2.500 2.500 0 1 0 0-5 2.500 2.500 0 0 0 0 5ZM8.500 19.500a2.500 2.500 0 1 0 0-5 2.500 2.500 0 0 0 0 5Z',
  lock: 'M6.500 10.500h11A1.500 1.500 0 0 1 19 12v7a1.500 1.500 0 0 1-1.500 1.500h-11A1.500 1.500 0 0 1 5 19v-7a1.500 1.500 0 0 1 1.500-1.500ZM8 10.500V8a4 4 0 0 1 8 0v2.500', flag: 'M5.500 21V4M5.500 4.500h12l-2.500 4 2.500 4h-12', hang: 'M3.500 14.500c4.500-5 12.500-5 17 0l-2 2.500-4-1.500v-2.300a9 9 0 0 0-5 0v2.300L5.500 17l-2-2.500Z',
  open: 'M13.500 4.500h6v6M19.500 4.500 11 13M17.500 14v4a1.500 1.500 0 0 1-1.500 1.500H6A1.500 1.500 0 0 1 4.500 18V8A1.500 1.500 0 0 1 6 6.500h4', net: 'M3.500 9.500a12.500 12.500 0 0 1 17 0M6.500 13a8 8 0 0 1 11 0M9.500 16.300a3.800 3.800 0 0 1 5 0M12 19.500v.01M4 4l16 16', shrink: 'M5 12h14', bolt: 'M13 3 5.500 13.500H11L10 21l8-11h-5.500L13 3Z', mail: 'M4.500 6h15v12h-15zM4.500 7l7.500 6 7.500-6', image: 'M5 4.500h14v15H5zM5 16l4.500-4.500 5 5L17 14l2 2M15 9v.01',
  pin: 'M9 3.500h6M10 3.500v5.500L6.500 13h11L14 9V3.500M12 13v7.500', fwd: 'M14.500 6 20 11.500 14.500 17M20 11.500H10a6 6 0 0 0-6 6V19', star: 'm12 3.500 2.600 5.400 5.900.8-4.300 4.100 1 5.900L12 16.900l-5.200 2.800 1-5.900-4.300-4.100 5.900-.8L12 3.500Z',
  timer: 'M12 21a8 8 0 1 0 0-16 8 8 0 0 0 0 16ZM12 9v4l2.500 1.500M9.500 2.500h5', poll: 'M5 20V11M12 20V4M19 20v-6', box: 'M3.500 5h17v4h-17zM5 9v10.500h14V9M10 13h4', shield: 'M12 3 5 6v5.500c0 4.400 3 8 7 9.500 4-1.500 7-5.100 7-9.500V6l-7-3ZM9 12l2 2 4-4'
};
export const flip = (label, note, on, set, off) => { const c = h('input', { type: 'checkbox', role: 'switch', checked: on, disabled: !!off, onchange: () => set(c.checked, c) }); return h('label.sw', null, h('span.g', null, label, note && h('small', null, note)), c); };
export const icon = n => svg('0 0 24 24', I[n]);
export const logo = () => svg('0 0 44 28', 'M12 6 4 14l8 8M32 6l8 8-8 8M13.500 14h2M28.500 14h2M18 21V7h2.500a6 6 0 0 1 6 6v2a6 6 0 0 1-6 6H18Z');
export const ib = (name, label, onclick, extra) => h('button.ib', { type: 'button', 'aria-label': label, title: label, onclick, ...extra }, icon(name));
export const btn = (text, onclick, cls = '', ic) => h('button.btn', { type: 'button', class: cls, onclick }, ic && icon(ic), text);

export const initials = n => { const w = n.trim().split(/\s+/); return ([...w[0]][0] + (w[1] ? [...w[1]][0] : '')).toUpperCase(); };
export const size = n => n < 1000 ? n + ' o' : n < 1e6 ? Math.round(n / 1e3) + ' Ko' : n < 1e9 ? (n / 1e6).toFixed(1).replace('.', ',') + ' Mo' : (n / 1e9).toFixed(2).replace('.', ',') + ' Go';
export const clock = ms => { const s = Math.max(0, Math.round(ms / 1000)); return s >= 3600 ? `${s / 3600 | 0}:${String((s / 60 | 0) % 60).padStart(2, '0')}:${String(s % 60).padStart(2, '0')}` : `${s / 60 | 0}:${String(s % 60).padStart(2, '0')}`; };
export const hour = t => new Date(t).toLocaleTimeString('fr', { hour: '2-digit', minute: '2-digit' });
const midnight = t => new Date(t).setHours(0, 0, 0, 0);
export const day = (t, short) => {
  const d = Math.round((midnight(Date.now()) - midnight(t)) / 864e5);
  if (d <= 0) return short ? hour(t) : 'Aujourd’hui';
  if (d === 1) return 'Hier';
  if (d < 7) return new Date(t).toLocaleDateString('fr', { weekday: short ? 'short' : 'long' });
  return new Date(t).toLocaleDateString('fr', short ? { day: '2-digit', month: '2-digit' } : { day: 'numeric', month: 'long', year: 'numeric' });
};
export const sameDay = (a, b) => midnight(a) === midnight(b);
export const uid = () => { const b = crypto.getRandomValues(new Uint8Array(12)); return [...b].map(x => x.toString(16).padStart(2, '0')).join(''); };

export const toast = text => {
  const t = h('.toast', null, text), box = document.getElementById('toasts');
  box.append(t); while (box.children.length > 3) box.firstChild.remove();
  setTimeout(() => t.remove(), 4200);
};
export const copy = async text => {
  try { await navigator.clipboard.writeText(text); }
  catch { const t = h('textarea', { class: 'sr' }); t.value = text; (document.querySelector('dialog[open]') || document.body).append(t); t.select(); document.execCommand('copy'); t.remove(); }
  toast('Copié');
};
export const dialog = (title, ...body) => {
  const d = h('dialog', { 'aria-label': title }, h('.dlg', null, h('header', null, h('h2', null, title), ib('x', 'Fermer', () => d.close())), body));
  d.addEventListener('click', e => { if (e.target === d) d.close(); });
  d.addEventListener('close', () => d.remove());
  document.body.append(d); d.showModal(); return d;
};

// Liens et mentions, construits en nœuds de texte. Seuls http et https deviennent cliquables.
const links = (text, names, self) => {
  const out = []; let last = 0;
  for (const m of text.matchAll(/https?:\/\/[^\s<>"]+[^\s<>".,;:!?)\]]|@[\p{L}\d_.-]+/gu)) {
    const isLink = m[0][0] !== '@', who = m[0].slice(1).toLowerCase();
    if (!isLink && !names.has(who)) continue;
    out.push(text.slice(last, m.index), isLink ? h('a', { href: m[0], target: '_blank', rel: 'noopener noreferrer' }, m[0]) : h('span.at', { class: who === self ? 'me' : '' }, m[0]));
    last = m.index + m[0].length;
  }
  out.push(text.slice(last)); return out;
};
// Mise en forme des messageries connues : **gras**, __italique__, ~~barré~~, `code`,
// ||texte caché|| et « > » en début de ligne pour une citation. Jamais de HTML.
const FMT = /\*\*([^*\n]+?)\*\*|__([^_\n]+?)__|~~([^~\n]+?)~~|\|\|([^|\n]+?)\|\||`([^`\n]+?)`/g;
const inline = (text, names, self) => {
  const out = []; let last = 0, L = t => links(t, names, self);
  for (const m of text.matchAll(FMT)) {
    const [, b, i, s, sp, c] = m;
    out.push(...L(text.slice(last, m.index)), b ? h('b', null, L(b)) : i ? h('i', null, L(i)) : s ? h('s', null, L(s)) : c ? h('code', null, c)
      : h('span.spoil', { tabIndex: 0, role: 'button', 'aria-label': 'Texte caché : toucher pour le voir', onclick: e => { e.stopPropagation(); e.currentTarget.classList.add('show'); e.currentTarget.removeAttribute('aria-label'); } }, sp));
    last = m.index + m[0].length;
  }
  out.push(...L(text.slice(last))); return out;
};
export const rich = (text, names, self) => {
  const out = [], lines = text.split('\n'); let quote = [];
  const shut = () => { if (quote.length) out.push(h('span.bq', null, inline(quote.join('\n'), names, self))); quote = []; };
  lines.forEach((l, i) => { if (/^>\s?/.test(l)) quote.push(l.replace(/^>\s?/, '')); else { shut(); out.push(...inline(l, names, self), i < lines.length - 1 ? '\n' : ''); } });
  shut(); return out;
};
export const plain = text => text.replace(/^>\s?/gm, '').replace(FMT, (_, b, i, s, sp, c) => b || i || s || c || '▒▒▒');

const WORDS = new Set('abstract and as assert async await auto bool boolean break case catch char class const constexpr continue def default del delete do double elif else end enum except export extends extern false final finally float fn for from func function go if implements import in include inline instanceof int interface is lambda let long match mut namespace new nil none not null operator or override package pass private protected pub public raise return select self short signed sizeof static string struct super switch template then this throw throws trait true try type typedef typeof undefined union unsigned use using var virtual void volatile where while with yield'.split(' '));
export const paint = code => {
  const out = [];
  const re = /(\/\/[^\n]*|\/\*[\s\S]*?\*\/|(?:^|(?<=\s))#[^\n]*|<!--[\s\S]*?-->)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|`(?:\\.|[^`\\])*`)|(\b\d[\w.]*\b)|([A-Za-z_]\w*)/g;
  let last = 0;
  for (const m of code.matchAll(re)) {
    const c = m[1] ? 'o' : m[2] ? 's' : m[3] ? 'u' : WORDS.has(m[4].toLowerCase()) ? 'k' : '';
    if (!c) continue;
    out.push(code.slice(last, m.index), h('span.' + c, null, m[0])); last = m.index + m[0].length;
  }
  out.push(code.slice(last)); return out;
};

// ---- QR (ISO/IEC 18004) : mode octets, correction M, versions 1 à 10 -----------
const EC = [0, [10, 1, 16, 0], [16, 1, 28, 0], [26, 1, 44, 0], [18, 2, 32, 0], [24, 2, 43, 0], [16, 4, 27, 0], [18, 4, 31, 0], [22, 2, 38, 2], [22, 3, 36, 2], [26, 4, 43, 1]];
const ALIGN = [0, [], [6, 18], [6, 22], [6, 26], [6, 30], [6, 34], [6, 22, 38], [6, 24, 42], [6, 26, 46], [6, 28, 50]];
const EXP = [], LOG = [];
for (let i = 0, x = 1; i < 255; i++) { EXP[i] = x; LOG[x] = i; x <<= 1; if (x & 256) x ^= 285; }
const mul = (a, b) => a && b ? EXP[(LOG[a] + LOG[b]) % 255] : 0;
const rs = (data, n) => {
  let g = [1];
  for (let i = 0; i < n; i++) { const t = Array(g.length + 1).fill(0); g.forEach((c, j) => { t[j] ^= c; t[j + 1] ^= mul(c, EXP[i]); }); g = t; }
  const r = [...data, ...Array(n).fill(0)];
  for (let i = 0; i < data.length; i++) { const f = r[i]; if (f) g.forEach((c, j) => r[i + j] ^= mul(c, f)); }
  return r.slice(data.length);
};
export const qrMatrix = text => {
  const bytes = [...new TextEncoder().encode(text)];
  let v = 1, cap;
  for (; v <= 10; v++) { const [, a, b, c] = EC[v]; cap = a * b + c * (b + 1); if (bytes.length + (v < 10 ? 2 : 3) <= cap) break; }
  if (v > 10) throw Error('texte trop long pour un QR');
  const bits = []; const put = (x, n) => { for (let i = n - 1; i >= 0; i--) bits.push(x >> i & 1); };
  put(4, 4); put(bytes.length, v < 10 ? 8 : 16); bytes.forEach(b => put(b, 8));
  for (let i = 0; i < 4 && bits.length < cap * 8; i++) bits.push(0);
  while (bits.length % 8) bits.push(0);
  const data = []; for (let i = 0; i < bits.length; i += 8) data.push(parseInt(bits.slice(i, i + 8).join(''), 2));
  for (let p = 236; data.length < cap; p ^= 253) data.push(p);
  const [n, a, b, c] = EC[v], blocks = []; let at = 0;
  for (let i = 0; i < a + c; i++) { const len = i < a ? b : b + 1; const d = data.slice(at, at + len); at += len; blocks.push([d, rs(d, n)]); }
  const seq = []; for (let i = 0; i <= b; i++) blocks.forEach(([d]) => i < d.length && seq.push(d[i])); for (let i = 0; i < n; i++) blocks.forEach(([, e]) => seq.push(e[i]));
  const N = 17 + 4 * v, base = Array.from({ length: N }, () => Array(N).fill(null));
  const set = (y, x, on) => { if (y >= 0 && x >= 0 && y < N && x < N) base[y][x] = on ? 1 : 0; };
  for (const [y, x] of [[0, 0], [0, N - 7], [N - 7, 0]]) for (let i = -1; i < 8; i++) for (let j = -1; j < 8; j++) { const r = Math.max(Math.abs(i - 3), Math.abs(j - 3)); set(y + i, x + j, r !== 2 && r !== 4); }
  for (let i = 8; i < N - 8; i++) { set(6, i, i % 2 === 0); set(i, 6, i % 2 === 0); }
  const al = ALIGN[v], end = al.length - 1;
  al.forEach((y, i) => al.forEach((x, j) => { if ((i === 0 && j === 0) || (i === 0 && j === end) || (i === end && j === 0)) return; for (let p = -2; p < 3; p++) for (let q = -2; q < 3; q++) set(y + p, x + q, Math.max(Math.abs(p), Math.abs(q)) !== 1); }));
  const format = mask => {
    let d = mask << 10; for (let i = 14; i >= 10; i--) if (d >> i & 1) d ^= 0x537 << (i - 10);
    const f = (mask << 10 | d) ^ 0x5412, bit = i => f >> i & 1;
    for (let i = 0; i < 6; i++) set(i, 8, bit(i)); set(7, 8, bit(6)); set(8, 8, bit(7)); set(8, 7, bit(8)); for (let i = 9; i < 15; i++) set(8, 14 - i, bit(i));
    for (let i = 0; i < 8; i++) set(8, N - 1 - i, bit(i)); for (let i = 8; i < 15; i++) set(N - 15 + i, 8, bit(i)); set(N - 8, 8, 1);
  };
  format(0);
  if (v >= 7) { let r = v << 12; for (let i = 17; i >= 12; i--) if (r >> i & 1) r ^= 0x1F25 << (i - 12); const w = v << 12 | r; for (let i = 0; i < 18; i++) { const o = w >> i & 1; set(i / 3 | 0, N - 11 + i % 3, o); set(N - 11 + i % 3, i / 3 | 0, o); } }
  const free = base.map(r => r.map(c => c === null)); let k = 0;
  for (let x = N - 1, up = true; x > 0; x -= 2, up = !up) { if (x === 6) x--; for (let i = 0; i < N; i++) { const y = up ? N - 1 - i : i; for (const q of [x, x - 1]) if (free[y][q]) { base[y][q] = k < seq.length * 8 ? seq[k >> 3] >> (7 - k % 8) & 1 : 0; k++; } } }
  const M = [(y, x) => (y + x) % 2, y => y % 2, (y, x) => x % 3, (y, x) => (y + x) % 3, (y, x) => ((y >> 1) + (x / 3 | 0)) % 2, (y, x) => y * x % 2 + y * x % 3, (y, x) => (y * x % 2 + y * x % 3) % 2, (y, x) => ((y + x) % 2 + y * x % 3) % 2];
  let best = null, low = Infinity;
  for (let m = 0; m < 8; m++) {
    format(m); const g = base.map((r, y) => r.map((c, x) => free[y][x] && M[m](y, x) === 0 ? c ^ 1 : c));
    let p = 0, dark = 0;
    for (const lines of [g, g[0].map((_, x) => g.map(r => r[x]))]) for (const r of lines) { let run = 1; for (let i = 1; i <= N; i++) { if (r[i] === r[i - 1]) run++; else { if (run >= 5) p += run - 2; run = 1; } } const s = r.join(''); for (const t of ['10111010000', '00001011101']) for (let i = s.indexOf(t); i >= 0; i = s.indexOf(t, i + 1)) p += 40; }
    for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) { dark += g[y][x]; if (y && x && g[y][x] === g[y - 1][x] && g[y][x] === g[y][x - 1] && g[y][x] === g[y - 1][x - 1]) p += 3; }
    p += Math.floor(Math.abs(dark * 20 / (N * N) - 10)) * 10;
    if (p < low) { low = p; best = g; }
  }
  return best;
};
export const qr = text => {
  const g = qrMatrix(text), N = g.length; let d = '';
  g.forEach((r, y) => r.forEach((c, x) => { if (c) d += `M${x + 4} ${y + 4}h1v1h-1z`; }));
  const s = svg(`0 0 ${N + 8} ${N + 8}`, d, ''); s.setAttribute('shape-rendering', 'crispEdges');
  return h('.qr', { role: 'img', 'aria-label': 'Code QR à scanner avec l’appareil photo' }, s);
};
