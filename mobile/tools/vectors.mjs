// DEVSKY — mobile/tools/vectors.mjs — vecteurs d'interopérabilité produits par le
// VRAI web/secret.js (pas une copie) : un message et un fichier de deux morceaux,
// chiffrés par la page web, que l'application Android doit déchiffrer à l'identique.
// Usage : node mobile/tools/vectors.mjs > mobile/android/app/src/test/resources/vectors.json
import { webcrypto } from 'node:crypto';
import { pathToFileURL, fileURLToPath } from 'node:url';
import path from 'node:path';

// IndexedDB minimal, en mémoire : juste ce que secret.js utilise.
const mem = new Map();
const req = (fn) => { const r = {}; queueMicrotask(() => { r.result = fn(); r.onsuccess?.(); }); return r; };
globalThis.indexedDB = { open: () => { const r = {}; queueMicrotask(() => { r.result = { createObjectStore: () => {}, transaction: () => { const t = { objectStore: () => ({ put: (v, k) => req(() => mem.set(k, v)), get: (k) => { const g = { result: mem.get(k) }; return g; } }) }; queueMicrotask(() => queueMicrotask(() => t.oncomplete?.())); return t; } }; r.onupgradeneeded?.(); r.onsuccess(); }); return r; } };
if (!globalThis.crypto) globalThis.crypto = webcrypto;

const here = path.dirname(fileURLToPath(import.meta.url));
const s = await import(pathToFileURL(path.join(here, '../../web/secret.js')).href);
const b64 = (u) => Buffer.from(u).toString('base64');

const pubA = await s.newKey(); // clé « navigateur », non exportable, restée dans secret.js
const B = await crypto.subtle.generateKey({ name: 'ECDH', namedCurve: 'P-256' }, true, ['deriveBits']); // clé « téléphone »
const pubB = b64(await crypto.subtle.exportKey('raw', B.publicKey));
const privB = b64(await crypto.subtle.exportKey('pkcs8', B.privateKey));
const conv = { id: 4242, members: [{ id: 1, key: pubA }, { id: 2, key: pubB }] };
const envelope = { k: 'text', t: 'Bonjour 👋 depuis la page web — **gras**', l: '' };
const text = await s.seal(conv, 1, envelope);
const data = new Uint8Array(70000).map((_, i) => (i * 31 + 7) & 255); // deux morceaux : 65536 + 4464
const f = await s.sealFile(conv, 1, new Blob([data]));
const p = await s.print(conv);
console.log(JSON.stringify({ conv: conv.id, pubA, pubB, privB, text, envelope, file: b64(new Uint8Array(await f.blob.arrayBuffer())), nonce: f.nonce,
  plainSha256: Buffer.from(await crypto.subtle.digest('SHA-256', data)).toString('hex'), plainSize: data.length, emoji: p.emoji.join(' '), code: p.code }, null, 1));
