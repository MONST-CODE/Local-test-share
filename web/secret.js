// DEVSKY — web/secret.js — conversations secrètes, chiffrées de bout en bout
// entre DEUX APPAREILS, comme les « chats secrets » de Telegram.
//
// - Une paire de clés ECDH P-256 par conversation, créée sur l'appareil. La clé
//   privée est rangée dans IndexedDB en clé NON EXPORTABLE : même la page ne peut
//   pas la lire, seulement s'en servir.
// - La clé commune vient d'ECDH puis HKDF-SHA-256 ; chaque message est chiffré en
//   AES-256-GCM. Le nœud ne voit passer que du chiffré et des clés publiques.
// - Les fichiers sont chiffrés par morceaux de 64 Kio : l'ordre et le nombre des
//   morceaux sont authentifiés, un fichier tronqué ou réordonné est refusé.
// - L'empreinte (émojis et chiffres) permet de vérifier en personne qu'aucun
//   intermédiaire, pas même l'ordinateur qui héberge, n'a substitué ses clés.
// Tout vient de WebCrypto, le chiffrement du navigateur : aucun algorithme écrit ici.
const enc = new TextEncoder(), dec = new TextDecoder(), PART = 65536;
const b64 = buf => { const u = new Uint8Array(buf); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode(...u.subarray(i, i + 32768)); return btoa(s); };
const unb64 = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));
const cat = (a, b) => { const o = new Uint8Array(a.byteLength + b.byteLength); o.set(new Uint8Array(a)); o.set(new Uint8Array(b), a.byteLength); return o; };

let db;
const base = () => db ??= new Promise((ok, no) => { const r = indexedDB.open('ldv-secret', 1); r.onupgradeneeded = () => r.result.createObjectStore('keys'); r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); });
const keys = async (mode, f) => { const d = await base(); return new Promise((ok, no) => { const t = d.transaction('keys', mode), r = f(t.objectStore('keys')); t.oncomplete = () => ok(r.result); t.onerror = t.onabort = () => no(t.error); }); };

// Nouvelle paire : la clé publique part au nœud, la clé privée ne quitte jamais cet appareil.
export const newKey = async () => {
  const k = await crypto.subtle.generateKey({ name: 'ECDH', namedCurve: 'P-256' }, false, ['deriveBits']), pub = b64(await crypto.subtle.exportKey('raw', k.publicKey));
  await keys('readwrite', s => s.put(k.privateKey, pub)); return pub;
};
export const hasKey = async pub => !!pub && !!(await keys('readonly', s => s.get(pub)).catch(() => null));

const pair = (c, me) => [c.members.find(m => m.id === me), c.members.find(m => m.id !== me)];
const shared = new Map();
const key = (c, me) => {
  const [a, b] = pair(c, me), id = c.id + a?.key + b?.key;
  if (!shared.has(id)) shared.set(id, (async () => {
    const own = await keys('readonly', s => s.get(a.key)); if (!own) throw Error('clé absente de cet appareil');
    const other = await crypto.subtle.importKey('raw', unb64(b.key), { name: 'ECDH', namedCurve: 'P-256' }, false, []);
    const bits = await crypto.subtle.deriveBits({ name: 'ECDH', public: other }, own, 256), hk = await crypto.subtle.importKey('raw', bits, 'HKDF', false, ['deriveKey']);
    return crypto.subtle.deriveKey({ name: 'HKDF', hash: 'SHA-256', salt: enc.encode('devsky secret ' + c.id), info: enc.encode([a.key, b.key].sort().join('|')) }, hk, { name: 'AES-GCM', length: 256 }, false, ['encrypt', 'decrypt']);
  })().catch(e => { shared.delete(id); throw e; }));
  return shared.get(id);
};
const aad = (c, x) => enc.encode('devsky/' + c.id + '/' + x);

export const seal = async (c, me, obj) => {
  const iv = crypto.getRandomValues(new Uint8Array(12)), ct = await crypto.subtle.encrypt({ name: 'AES-GCM', iv, additionalData: aad(c, 'm') }, await key(c, me), enc.encode(JSON.stringify(obj)));
  return 'e1.' + b64(cat(iv, ct));
};
export const open = async (c, me, text) => {
  if (!text?.startsWith('e1.')) throw Error('pas chiffré');
  const raw = unb64(text.slice(3));
  return JSON.parse(dec.decode(await crypto.subtle.decrypt({ name: 'AES-GCM', iv: raw.subarray(0, 12), additionalData: aad(c, 'm') }, await key(c, me), raw.subarray(12))));
};

const nonce = (start, i) => { const n = start.slice(); const v = new DataView(n.buffer); v.setUint32(8, v.getUint32(8) ^ i); return n; };
export const sealFile = async (c, me, blob) => {
  const k = await key(c, me), start = crypto.getRandomValues(new Uint8Array(12)), total = Math.max(1, Math.ceil(blob.size / PART)), out = [];
  for (let i = 0; i < total; i++) out.push(await crypto.subtle.encrypt({ name: 'AES-GCM', iv: nonce(start, i), additionalData: aad(c, 'f' + i + '/' + total) }, k, await blob.slice(i * PART, (i + 1) * PART).arrayBuffer()));
  return { blob: new Blob(out, { type: 'application/octet-stream' }), nonce: b64(start) };
};
export const openFile = async (c, me, buf, start, mime) => {
  const k = await key(c, me), s = unb64(start), u = new Uint8Array(buf), total = Math.max(1, Math.ceil(u.length / (PART + 16))), out = [];
  for (let i = 0; i < total; i++) out.push(await crypto.subtle.decrypt({ name: 'AES-GCM', iv: nonce(s, i), additionalData: aad(c, 'f' + i + '/' + total) }, k, u.subarray(i * (PART + 16), (i + 1) * (PART + 16))));
  return new Blob(out, { type: mime || 'application/octet-stream' });
};

// Empreinte commune aux deux appareils : la même chez les deux = aucune clé substituée.
const EMO = ['🐶', '🐱', '🦁', '🐯', '🦊', '🐻', '🐼', '🐨', '🐸', '🐵', '🦉', '🐧', '🐢', '🐙', '🦋', '🐝', '🌵', '🌻', '🍀', '🍁', '🍄', '🌍', '🌙', '⭐', '🔥', '🌈', '⚡', '💧', '🍎', '🍋', '🍇', '🍉', '🥥', '🥑', '🌽', '🍞', '🧀', '🍕', '⚽', '🏀', '🎲', '🎸', '🎺', '🚗', '🚲', '🚀', '⛵', '🏠', '⏰', '💡', '🔑', '📌', '🎁', '🎈', '📷', '🔔', '💎', '👑', '🧭', '🧩', '🎯', '🐳', '🦒', '🍒'];
export const print = async c => {
  const h = new Uint8Array(await crypto.subtle.digest('SHA-256', enc.encode(c.members.map(m => m.key).sort().join('|'))));
  return { emoji: [...h.subarray(0, 8)].map(x => EMO[x % 64]), code: [...h.subarray(8, 24)].map(x => x.toString(16).padStart(2, '0')).join('').match(/.{4}/g).join(' ') };
};
