// Relecture indépendante des QR : constantes de la norme, décodage à l'envers,
// syndromes Reed-Solomon. Aucune fonction partagée avec web/kit.js.
globalThis.document = { getElementById: () => null };
const { qrMatrix } = await import('../../web/kit.js');
let checks = 0, bad = 0; const ok = (x, w) => { checks++; if (!x) { bad++; console.log('  ECHEC', w); } };
const FORMATS = ['101010000010010', '101000100100101', '101111001111100', '101101101001011', '100010111111001', '100000011001110', '100111110010111', '100101010100000']; // niveau M, masques 0 à 7
const VERSIONS = { 7: '000111110010010100', 8: '001000010110111100', 9: '001001101010011001', 10: '001010010011010011' };
const BLOCKS = [0, [[16, 26]], [[28, 44]], [[44, 70]], [[32, 50], [32, 50]], [[43, 67], [43, 67]], Array(4).fill([27, 43]), Array(4).fill([31, 49]), [[38, 60], [38, 60], [39, 61], [39, 61]], [...Array(3).fill([36, 58]), [37, 59], [37, 59]], [...Array(4).fill([43, 69]), [44, 70]]];
const CENTERS = [0, [], [18], [22], [26], [30], [34], [22, 38], [24, 42], [26, 46], [28, 50]];
const gf = (a, b) => { let r = 0; while (b) { if (b & 1) r ^= a; a <<= 1; if (a & 256) a ^= 0x11d; b >>= 1; } return r; };
const read = m => {
  const N = m.length, v = (N - 17) / 4, at = (r, c) => m[r][c];
  const f1 = [0, 1, 2, 3, 4, 5, 7, 8].map(c => at(8, c)).concat([7, 5, 4, 3, 2, 1, 0].map(r => at(r, 8))).join(''), f2 = [1, 2, 3, 4, 5, 6, 7].map(i => at(N - i, 8)).concat([8, 7, 6, 5, 4, 3, 2, 1].map(i => at(8, N - i))).join('');
  ok(f1 === f2, 'deux copies du format'); const mask = FORMATS.indexOf(f1); ok(mask >= 0, 'format inconnu ' + f1); ok(at(N - 8, 8) === 1, 'module sombre');
  if (v >= 7) { let a = '', b = ''; for (let i = 17; i >= 0; i--) { a += at(Math.floor(i / 3), N - 11 + i % 3); b += at(N - 11 + i % 3, Math.floor(i / 3)); } ok(a === VERSIONS[v] && b === a, 'version ' + v); }
  const cs = [6, ...CENTERS[v]], fixed = (r, c) => (r < 9 && c < 9) || (r < 9 && c >= N - 8) || (r >= N - 8 && c < 9) || r === 6 || c === 6 || (v >= 7 && ((r < 6 && c >= N - 11) || (c < 6 && r >= N - 11))) || (v > 1 && cs.some(y => cs.some(x => !(y === 6 && x === 6) && !(y === 6 && x === N - 7) && !(y === N - 7 && x === 6) && Math.abs(r - y) < 3 && Math.abs(c - x) < 3)));
  for (const [y, x] of [[0, 0], [0, N - 7], [N - 7, 0]]) for (let i = 0; i < 7; i++) for (let j = 0; j < 7; j++) ok(at(y + i, x + j) === +(i === 0 || i === 6 || j === 0 || j === 6 || (i > 1 && i < 5 && j > 1 && j < 5)), 'repère');
  const flip = [(i, j) => (i + j) % 2, i => i % 2, (i, j) => j % 3, (i, j) => (i + j) % 3, (i, j) => (Math.floor(i / 2) + Math.floor(j / 3)) % 2, (i, j) => (i * j) % 2 + (i * j) % 3, (i, j) => ((i * j) % 2 + (i * j) % 3) % 2, (i, j) => ((i + j) % 2 + (i * j) % 3) % 2][mask];
  const bits = []; let up = true; for (let c = N - 1; c > 0; c -= 2) { if (c === 6) c = 5; for (let k = 0; k < N; k++) for (const x of [c, c - 1]) { const r = up ? N - 1 - k : k; if (!fixed(r, x)) bits.push(at(r, x) ^ (flip(r, x) === 0 ? 1 : 0)); } up = !up; }
  const words = []; for (let i = 0; i + 8 <= bits.length; i += 8) words.push(bits.slice(i, i + 8).reduce((a, b) => a * 2 + b, 0));
  const B = BLOCKS[v].map(([k, n]) => ({ k, n, d: [], e: [] })); let p = 0; for (let i = 0; i < Math.max(...B.map(b => b.k)); i++) for (const b of B) if (i < b.k) b.d.push(words[p++]); for (let i = 0; i < B[0].n - B[0].k; i++) for (const b of B) b.e.push(words[p++]);
  for (const b of B) { let a = 1; for (let i = 0; i < b.e.length; i++) { let s = 0; for (const w of [...b.d, ...b.e]) s = gf(s, a) ^ w; ok(s === 0, 'syndrome v' + v); a = gf(a, 2); } }
  const s = B.flatMap(b => b.d).map(x => x.toString(2).padStart(8, '0')).join(''); ok(s.slice(0, 4) === '0100', 'mode octets'); const w = v < 10 ? 8 : 16, n = parseInt(s.slice(4, 4 + w), 2), out = []; for (let i = 0; i < n; i++) out.push(parseInt(s.slice(4 + w + 8 * i, 12 + w + 8 * i), 2)); return { v, mask, text: new TextDecoder().decode(new Uint8Array(out)) };
};
const vs = new Set(), masks = new Set(); let seed = 7; const rnd = n => (seed = (seed * 48271) % 2147483647) % n;
for (let len = 1; len <= 211; len++) { const t = Array.from({ length: len }, () => String.fromCharCode(33 + rnd(90))).join(''), r = read(qrMatrix(t)); ok(r.text === t, 'texte de ' + len); vs.add(r.v); masks.add(r.mask); }
ok(read(qrMatrix('https://192.168.43.1:23701/#i=ABCD-EFGH-JKMN-PQRS é')).text.endsWith('é'), 'lien réel'); ok(vs.size === 10, 'versions ' + [...vs]); ok(masks.size > 5, 'masques ' + [...masks]);
try { qrMatrix('x'.repeat(300)); ok(false, 'trop long accepté'); } catch { ok(true, ''); }
console.log(`qr : ${checks} vérifications, ${bad} échecs`); process.exit(bad ? 1 : 0);
