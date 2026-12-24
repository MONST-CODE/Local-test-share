// DEVSKY — mobile/tools/check-vectors.mjs — refait, avec node:crypto (et non WebCrypto),
// exactement les étapes de Secret.kt et Secret.swift, sur les vecteurs produits par le
// vrai web/secret.js. Si ce script passe, la recette décrite dans les applications est
// la bonne, octet pour octet.
// Usage : node mobile/tools/check-vectors.mjs mobile/android/app/src/test/resources/vectors.json
import { createPrivateKey, createPublicKey, diffieHellman, hkdfSync, createDecipheriv, createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';

const v = JSON.parse(readFileSync(process.argv[2], 'utf8'));
const SPKI = Buffer.from('3059301306072a8648ce3d020106082a8648ce3d030107034200', 'hex');
const own = createPrivateKey({ key: Buffer.from(v.privB, 'base64'), format: 'der', type: 'pkcs8' });
const other = createPublicKey({ key: Buffer.concat([SPKI, Buffer.from(v.pubA, 'base64')]), format: 'der', type: 'spki' });
const bits = diffieHellman({ privateKey: own, publicKey: other });
const key = Buffer.from(hkdfSync('sha256', bits, Buffer.from('devsky secret ' + v.conv), Buffer.from([v.pubB, v.pubA].sort().join('|')), 32));
const open = (iv, data, aad) => { const d = createDecipheriv('aes-256-gcm', key, iv); d.setAAD(Buffer.from(aad)); d.setAuthTag(data.subarray(-16)); return Buffer.concat([d.update(data.subarray(0, -16)), d.final()]); };

const raw = Buffer.from(v.text.slice(3), 'base64');
const msg = JSON.parse(open(raw.subarray(0, 12), raw.subarray(12), `devsky/${v.conv}/m`).toString());
if (JSON.stringify(msg) !== JSON.stringify(v.envelope)) throw Error('message différent');

const file = Buffer.from(v.file, 'base64'), start = Buffer.from(v.nonce, 'base64'), step = 65536 + 16, total = Math.max(1, Math.ceil(file.length / step)), parts = [];
for (let i = 0; i < total; i++) { const n = Buffer.from(start); n.writeUInt32BE((n.readUInt32BE(8) ^ i) >>> 0, 8); parts.push(open(n, file.subarray(i * step, (i + 1) * step), `devsky/${v.conv}/f${i}/${total}`)); }
const plain = Buffer.concat(parts);
if (plain.length !== v.plainSize || createHash('sha256').update(plain).digest('hex') !== v.plainSha256) throw Error('fichier différent');

const EMO = ['🐶', '🐱', '🦁', '🐯', '🦊', '🐻', '🐼', '🐨', '🐸', '🐵', '🦉', '🐧', '🐢', '🐙', '🦋', '🐝', '🌵', '🌻', '🍀', '🍁', '🍄', '🌍', '🌙', '⭐', '🔥', '🌈', '⚡', '💧', '🍎', '🍋', '🍇', '🍉', '🥥', '🥑', '🌽', '🍞', '🧀', '🍕', '⚽', '🏀', '🎲', '🎸', '🎺', '🚗', '🚲', '🚀', '⛵', '🏠', '⏰', '💡', '🔑', '📌', '🎁', '🎈', '📷', '🔔', '💎', '👑', '🧭', '🧩', '🎯', '🐳', '🦒', '🍒'];
const h = createHash('sha256').update([v.pubA, v.pubB].sort().join('|')).digest();
if ([...h.subarray(0, 8)].map(x => EMO[x % 64]).join(' ') !== v.emoji || h.subarray(8, 24).toString('hex').match(/.{4}/g).join(' ') !== v.code) throw Error('empreinte différente');
console.log(`vecteurs vérifiés : message, fichier de ${total} morceaux (${plain.length} octets), empreinte`);
