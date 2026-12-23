// LDEVLINK237 — tests/web/bad_network_test.mjs — la 3G instable, simulée.
//
//   node tests/web/bad_network_test.mjs <ldevlink237.exe>
//
// Un relais TCP entre le téléphone et le nœud impose 50 kb/s, 300 ms de délai
// ajoutés et des coupures nettes répétées. TCP masque la perte de paquets : elle
// est rendue ici par des arrêts aléatoires, comme le voit l'application.
// Exigence : aucun message perdu, aucun double, une photo qui finit par passer.
import { spawn } from 'child_process'; import fs from 'fs'; import os from 'os'; import path from 'path'; import net from 'net'; import tls from 'tls'; import https from 'https';
import { Client } from './client.mjs';
const exe = path.resolve(process.argv[2]), dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ldv-3g-')), port = 28000 + (process.pid % 900) * 2, pause = ms => new Promise(r => setTimeout(r, ms));
let proc, seed = 5, checks = 0, bad = 0; const rnd = n => (seed = seed * 48271 % 2147483647) % n, ok = (x, w) => { checks++; if (!x) { bad++; console.log('  ECHEC', w); } };
let where = 'envoi'; setTimeout(() => { console.log('  BLOQUÉ', where, cuts); proc?.kill(); process.exit(1); }, 100000).unref();
const info = await new Promise(yes => { proc = spawn(exe, ['--donnees', dir, '--port', String(port), '--adresse', '127.0.0.1', '--sans-navigateur']); let o = ''; proc.stdout.on('data', d => { o += d; if (o.includes('Ctrl+C')) yes({ once: /#o=(\w+)/.exec(o)[1], lan: /(https:\S+)/.exec(o)[1] }); }); });
const L = `http://127.0.0.1:${port}`, lan = new URL(info.lan);
// --- la mauvaise ligne ---
const RATE = 50000 / 8, DELAY = 300, live = new Set(); let down = false, cuts = 0, carried = 0;
const pipe = (from, to) => {
  let free = Date.now(); // les données avancent par paquets de 1 400 octets : une coupure ne perd que ce qui est en route.
  from.on('data', d => { carried += d.length; from.pause(); for (let i = 0; i < d.length; i += 1400) { const p = d.subarray(i, i + 1400), now = Date.now(); free = Math.max(free, now) + p.length / RATE * 1000 + (rnd(40) === 0 ? 400 : 0); setTimeout(() => { if (!to.destroyed) to.write(p); }, free - now + DELAY); } setTimeout(() => from.resume(), Math.max(0, free - Date.now() - 300)); });
  // Une fin normale arrive APRÈS les données en route ; seule une coupure les perd.
  from.on('end', () => setTimeout(() => { if (!to.destroyed) to.end(); }, Math.max(0, free - Date.now()) + DELAY));
};
const line = net.createServer({ highWaterMark: 2048, allowHalfOpen: true }, a => { if (down) return a.destroy(); const b = net.connect({ port: +lan.port, host: lan.hostname, highWaterMark: 2048, allowHalfOpen: true }); for (const s of [a, b]) { live.add(s); s.on('error', () => {}).on('close', () => { live.delete(s); a.destroy(); b.destroy(); }); } pipe(a, b); pipe(b, a); });
await new Promise(r => line.listen(0, lan.hostname, r)); const slow = `https://${lan.hostname}:${line.address().port}`;
const cut = async ms => { cuts++; down = true; for (const s of live) s.destroy(); await pause(ms); down = false; };
try {
  const me = await Client.enter(L, '/api/claim', { once: info.once }, 'Nathan'), code = (await me.ask('invite')).code, first = await Client.enter(info.lan, '/api/join', { code }, 'Maman'), conv = (await me.ask('direct', { user: first.me })).conv; first.close();
  // L'adresse demandée reste celle du nœud (il vérifie le nom d'hôte) ; seule la connexion passe par la ligne.
  const Agent = globalThis[Symbol.for('undici.globalDispatcher.1')].constructor, viaLine = new Agent({ connect: (_, done) => { const s = tls.connect({ port: line.address().port, host: lan.hostname, rejectUnauthorized: false, ALPNProtocols: ['http/1.1'] }, () => done(null, s)); s.on('error', e => done(e)); } });
  const phone = new Client(info.lan, first.token, viaLine); phone.rev = 0;
  let stop = false; const cutter = (async () => { while (!stop) { await pause(8000 + rnd(5000)); if (!stop) await cut(1500 + rnd(2500)); } })();
  const waiting = Array.from({ length: 60 }, (_, i) => ({ cid: 'm' + i, text: `message ${i}` })), t0 = Date.now(); let sentAgain = 0;
  // Même règle que l'application : garder, renvoyer avec le même identifiant, attendre l'accusé.
  const late = (p, ms) => Promise.race([p, pause(ms).then(() => { throw Error('long'); })]);
  const mine = (async () => { while (waiting.length) { try { if (phone.closed || !phone.ws) await late(phone.open(), 8000); const batch = waiting.slice(0, 16), done = await Promise.all(batch.map(m => late(phone.ask('post', { conv, cid: m.cid, kind: 'text', text: m.text }), 8000).catch(() => ({ cut: true })))); batch.forEach((m, i) => { if (done[i].ok) waiting.splice(waiting.indexOf(m), 1); }); if (done.some(r => r.cut)) throw Error('coupé'); } catch { sentAgain++; try { phone.close(); } catch { /* déjà fermé */ } phone.closed = true; await pause(300); } } })();
  const theirs = (async () => { for (let i = 0; i < 40; i++) { await me.ask('post', { conv, cid: 'n' + i, kind: 'text', text: `réponse ${i}` }); await pause(400); } })();
  await Promise.all([mine, theirs]);
  where = 'photo'; const photo = Buffer.alloc(40000, 7), file = await (async () => { for (;;) { try { if (phone.closed) await late(phone.open(), 8000); const r = await late(phone.ask('file', { conv, name: 'photo.jpg', mime: 'image/jpeg', size: photo.length }), 8000); if (r.file) return r.file; } catch { phone.closed = true; } await pause(300); } })();
  const keep = new https.Agent({ keepAlive: true, maxSockets: 1 }), call = (method, p, body) => new Promise((yes, no) => { const q = https.request(slow + p, { method, rejectUnauthorized: false, agent: keep, timeout: 12000, headers: { Host: lan.host, Authorization: 'Bearer ' + phone.token, 'Content-Length': body?.length || 0 } }, r => { let s = ''; r.on('data', d => s += d).on('end', () => { try { yes(JSON.parse(s)); } catch (e) { no(e); } }).on('error', no); }); q.on('error', no).on('timeout', () => q.destroy(Error('long'))); q.end(body); });
  // Comme web/net.js : on tente à la position connue ; le nœud répond par la sienne si elle diffère.
  let have = 0, tries = 0; while (have < photo.length && tries < 60) { tries++; try { have = (await call('PUT', `/api/file/${file}?at=${have}`, photo.subarray(have))).have ?? have; } catch { await pause(500); } }
  stop = true; await cutter; ok(have === photo.length, 'photo complète : ' + have);
  const end = Date.now() + 15000; let texts = []; while (Date.now() < end) { if (phone.closed) try { await phone.open(); } catch { await pause(300); } texts = [...phone.msgs.values()].map(m => m.text); if (texts.length >= 100) break; await pause(200); }
  const at = [...me.msgs.values()].map(m => m.text); ok(at.length === 100 && new Set(at).size === 100, `chez l'hôte : ${at.length} messages, ${new Set(at).size} différents`); ok(texts.length === 100 && new Set(texts).size === 100, `sur le téléphone : ${texts.length}, ${new Set(texts).size} différents`);
  const order = at.filter(t => t?.startsWith('message ')).map(t => +t.slice(8)); ok(order.every((n, i) => n === i), 'ordre conservé'); ok(cuts >= 2, 'coupures ' + cuts);
  console.log(`  ${cuts} coupures, ${sentAgain} renvois, photo de 40 Ko en ${tries} essais, ${Math.round(carried / 1000)} Ko transportés, ${Math.round((Date.now() - t0) / 1000)} s`);
} catch (e) { bad++; console.log('  ARRÊT', e); }
line.close(); for (const s of live) s.destroy(); proc.kill(); await pause(300); fs.rmSync(dir, { recursive: true, force: true, maxRetries: 5 });
console.log(`mauvais-reseau : ${checks} vérifications, ${bad} échecs`); process.exit(bad ? 1 : 0);
