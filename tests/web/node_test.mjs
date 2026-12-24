// DEVSKY — tests/web/node_test.mjs — le nœud vu de l'extérieur.
//
//   node tests/web/node_test.mjs <DEVSKY.exe>
//
// Un vrai programme, de vrais sockets, un client HTTP/TLS/WebSocket écrit par
// d'autres (Node.js) : ce que le C++ croit correct ne suffit pas.
import { spawn } from 'child_process'; import fs from 'fs'; import os from 'os'; import path from 'path'; import net from 'net'; import tls from 'tls'; import http from 'http'; import https from 'https';
import { Client, json } from './client.mjs'; import { start as fakeApp } from './fake_app.mjs';
const exe = path.resolve(process.argv[2]), dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ldv-node-')), port = 24000 + (process.pid % 900) * 2;
let checks = 0, bad = 0, group = '';
setTimeout(() => { console.log(`  BLOQUÉ dans [${group}] après ${checks} vérifications`); proc?.kill(); process.exit(1); }, 150000).unref();
const ok = (x, what) => { checks++; if (!x) { bad++; console.log(`  ECHEC [${group}] ${what}`); } return x; };
const same = (a, b, what) => ok(JSON.stringify(a) === JSON.stringify(b), `${what} : ${JSON.stringify(a)} au lieu de ${JSON.stringify(b)}`);
const pause = ms => new Promise(r => setTimeout(r, ms));
let proc; const run = () => new Promise((yes, no) => {
  proc = spawn(exe, ['--donnees', dir, '--port', String(port), '--adresse', '127.0.0.1', '--sans-navigateur'], { stdio: ['ignore', 'pipe', 'pipe'] }); let out = '';
  proc.stdout.on('data', d => { out += d; if (out.includes('Ctrl+C')) yes({ once: /#o=(\w+)/.exec(out)?.[1], lan: /(https:\S+)/.exec(out)?.[1], print: /Empreinte\s*:\s*(\w+)/.exec(out)?.[1] }); });
  proc.stderr.on('data', d => process.stderr.write(d)); proc.on('exit', c => no(Error('arrêté, code ' + c)));
});
// Requête brute : octets exacts en entrée, réponse complète en sortie.
const raw = (text, { p = port, secure, host = '127.0.0.1', wait = 1500 } = {}) => new Promise(r => { let got = ''; const s = secure ? tls.connect({ port: p, host, rejectUnauthorized: false }, () => s.write(text)) : net.connect(p, host, () => s.write(text)); const end = () => { clearTimeout(t); s.destroy(); r(got); }; const t = setTimeout(end, wait); s.on('data', d => got += d.toString('latin1')).on('close', end).on('error', end); });
const web = (url, opt = {}) => new Promise((yes, no) => { const q = (url.startsWith('https') ? https : http).request(url, { rejectUnauthorized: false, method: opt.method || 'GET', headers: opt.headers || {} }, r => { const b = []; r.on('data', d => b.push(d)).on('end', () => yes({ status: r.statusCode, headers: r.headers, body: Buffer.concat(b) })).on('error', no); }); q.on('error', no); q.end(opt.body); });

const { once, lan, print } = await run(); const L = `http://127.0.0.1:${port}`, app = await fakeApp(), lanHost = new URL(lan).hostname, lanPort = +new URL(lan).port;
try {
  group = 'page';
  const home = await web(L + '/'); same(home.status, 200, 'accueil'); ok(/script-src 'self'/.test(home.headers['content-security-policy']) && !/unsafe/.test(home.headers['content-security-policy']), 'CSP stricte');
  same((await web(L + '/', { headers: { 'if-none-match': home.headers.etag } })).status, 304, 'page déjà connue : rien à retélécharger');
  let weight = 0; for (const f of ['/', '/app.css', '/app.js', '/kit.js', '/net.js', '/theme.js', '/icon.svg', '/app.webmanifest']) { const r = await web(L + f); same(r.status, 200, f); weight += r.body.length; } ok(weight < 130000, 'poids total ' + weight); for (const f of ['/call.js', '/more.js', '/menus.js', '/secret.js', '/settings.js', '/status.js']) same((await web(L + f)).status, 200, 'chargé à la demande ' + f);
  for (const p of ['/../journal.jsonl', '/%2e%2e/journal.jsonl', '/journal.jsonl', '/fichiers/1.bin', '/web/app.js', '//etc/passwd']) ok((await raw(`GET ${p} HTTP/1.1\r\nHost: 127.0.0.1:${port}\r\nConnection: close\r\n\r\n`)).match(/^HTTP\/1.1 (404|400)/), 'traversée ' + p);

  group = 'http hostile';
  const H = `Host: 127.0.0.1:${port}\r\n`, st = t => +(/^HTTP\/1.1 (\d+)/.exec(t)?.[1] || 0);
  same(st(await raw(`GET / HTTP/1.1\r\nHost: pirate.example\r\n\r\n`)), 421, 'autre nom d’hôte (DNS rebinding)');
  same(st(await raw(`GET / HTTP/1.1\r\n\r\n`)), 400, 'sans hôte');
  same(st(await raw(`POST /api/join HTTP/1.1\r\n${H}Origin: https://pirate.example\r\nContent-Length: 2\r\n\r\n{}`)), 403, 'origine étrangère');
  same(st(await raw(`POST /api/join HTTP/1.1\r\n${H}Content-Length: 2\r\nTransfer-Encoding: chunked\r\n\r\n{}`)), 400, 'deux longueurs (désynchronisation)');
  same(st(await raw(`POST /api/join HTTP/1.1\r\n${H}Content-Length: 2\r\nContent-Length: 3\r\n\r\n{}`)), 400, 'longueurs contradictoires');
  same(st(await raw(`POST /api/join HTTP/1.1\r\n${H}Content-Length: 99999999\r\n\r\n`)), 400, 'corps énorme annoncé');
  same(st(await raw(`POST /api/join HTTP/1.1\r\n${H}Content-Length: -1\r\n\r\n`)), 400, 'longueur négative');
  for (const [t, w] of [['GET / HTTP/1.1\r\n' + H + 'X: ' + 'a'.repeat(70000) + '\r\n\r\n', 'en-tête géant'], ['GET /\x00 HTTP/1.1\r\n' + H + '\r\n', 'octet nul'], ['n’importe quoi\r\n\r\n', 'pas du HTTP'], ['GET / HTTP/1.1\r\n' + H + ' suite: 1\r\n\r\n', 'ligne repliée'], ['GET / HTTP/1.1\r\nHost : 127.0.0.1\r\n\r\n', 'espace avant deux-points']]) ok([0, 400, 421].includes(st(await raw(t))), w);
  same(st(await raw(`DELETE / HTTP/1.1\r\n${H}\r\n`)), 405, 'méthode refusée');
  ok(!(await raw('GET / HTTP/1.1\r\nHost: ' + new URL(lan).host + '\r\n\r\n', { p: lanPort, host: lanHost })).includes('200'), 'aucune réponse en clair sur le réseau');
  same(st(await raw(`GET / HTTP/1.1\r\nHost: ${new URL(lan).host}\r\nConnection: close\r\n\r\n`, { p: lanPort, host: lanHost, secure: true })), 200, 'TLS sur le réseau');
  const cert = await new Promise(r => { const s = tls.connect({ port: lanPort, host: lanHost, rejectUnauthorized: false }, () => { r({ fp: s.getPeerCertificate().fingerprint256.replaceAll(':', '').toLowerCase(), v: s.getProtocol() }); s.destroy(); }); });
  same(cert, { fp: print, v: 'TLSv1.3' }, 'empreinte affichée = certificat servi');
  await new Promise(r => { const s = tls.connect({ port: lanPort, host: lanHost, rejectUnauthorized: false, maxVersion: 'TLSv1.2' }, () => { ok(false, 'TLS 1.2 accepté'); s.destroy(); r(); }); s.on('error', () => { ok(true, ''); r(); }); });

  group = 'entrée';
  same((await json(L, '/api/claim', { once: 'f'.repeat(64), name: 'X' })).status, 403, 'faux lien de propriétaire');
  same((await json(lan, '/api/claim', { once, name: 'X' })).status, 404, 'lien de propriétaire refusé depuis le réseau');
  same((await json(L, '/api/claim', { once })).need, 'name', 'demande le nom');
  const me = await Client.enter(L, '/api/claim', { once }, 'Nathan'); same((await json(L, '/api/claim', { once, name: 'Voleur' })).status, 403, 'lien de propriétaire à usage unique');
  const inv = await me.ask('invite'), J = (n, code = inv.code) => Client.enter(lan, '/api/join', { code }, n);
  same((await json(lan, '/api/join', { code: 'AAAA-AAAA-AAAA-AAAA', name: 'X' })).status, 403, 'mauvais code');
  const awa = await J('Awa'), paul = await J('Paul'), eve = await J('Eve'); ok(!awa.hello.owner && me.hello.owner, 'un seul propriétaire');
  ok((await awa.ask('invite')).err, 'un invité ne peut pas inviter'); ok((await awa.ask('share.scan')).err && (await awa.ask('rx.start')).err, 'actions de l’hôte refusées aux invités');
  const dev = await me.ask('device'), phone = await J('ignoré', dev.code); same(phone.me, me.me, 'deuxième appareil, même compte'); ok(!phone.hello.owner && (await phone.ask('share.scan')).err, 'le téléphone du propriétaire ne pilote pas l’ordinateur à distance'); same((await json(lan, '/api/join', { code: dev.code })).status, 403, 'code d’appareil à usage unique');
  ok(await new Client(L, '0'.repeat(64)).open().then(() => false, () => true), 'jeton faux');

  group = 'messages';
  const g = (await me.ask('group', { title: 'Famille', members: [awa.me, paul.me] })).conv;
  const say = (c, conv, text, x = {}) => c.ask('post', { conv, cid: 't' + Math.random().toString(36).slice(2), kind: 'text', text, ...x });
  const m1 = (await say(awa, g, 'Bonjour <b>tous</b> 👋🏾')).msg; await paul.until(e => e.t === 'sync' && e.d.msgs.some(m => m.id === m1)); same(paul.msgs.get(m1).text, 'Bonjour <b>tous</b> 👋🏾', 'texte rendu à l’identique');
  const a = await me.ask('post', { conv: g, cid: 'double', kind: 'text', text: 'une fois' }), b = await me.ask('post', { conv: g, cid: 'double', kind: 'text', text: 'une fois' }); same(b.msg, a.msg, 'envoi répété : un seul message');
  await pause(100); ok(!eve.convs.has(g) && ![...eve.msgs.values()].some(m => m.conv === g), 'rien ne fuit hors du groupe');
  for (const [op, x] of [['post', { conv: g, cid: 'z', kind: 'text', text: 'x' }], ['react', { msg: m1, emoji: '👍', on: true }], ['edit', { msg: m1, text: 'x' }], ['delete', { msg: m1 }], ['read', { conv: g, upto: m1 }], ['typing', { conv: g }], ['call.join', { conv: g }], ['group.title', { conv: g, title: 'pris' }], ['group.member', { conv: g, user: eve.me, on: true }]]) ok((await eve.ask(op, x)).err, 'intruse : ' + op);
  same((await eve.ask('history', { conv: g })).msgs, [], 'intruse : historique'); same((await eve.ask('search', { conv: 0, q: 'Bonjour' })).msgs, [], 'intruse : recherche');
  ok((await paul.ask('edit', { msg: m1, text: 'faux' })).err, 'modifier le message d’un autre'); ok((await paul.ask('delete', { msg: m1 })).err, 'supprimer le message d’un autre');
  ok((await say(paul, g, '')).err && (await say(paul, g, 'x'.repeat(20000))).err, 'vide ou trop long'); ok((await paul.ask('post', { conv: g, cid: 'k', kind: 'call', text: 'x' })).err && (await paul.ask('post', { conv: g, cid: 'k2', kind: 'share', text: 'x' })).err && (await paul.ask('post', { conv: g, cid: 'k3', kind: 'info', text: 'x' })).err, 'faux message système');
  await awa.ask('edit', { msg: m1, text: 'Bonsoir' }); await paul.ask('react', { msg: m1, emoji: '❤️', on: true }); await pause(150); same([paul.msgs.get(m1).text, !!paul.msgs.get(m1).edited, me.msgs.get(m1).react['❤️']], ['Bonsoir', true, [paul.me]], 'modification et réaction');
  await awa.ask('delete', { msg: m1 }); await pause(100); ok(me.msgs.get(m1).del && !me.msgs.get(m1).text, 'texte supprimé vraiment retiré');
  const d = (await eve.ask('direct', { user: awa.me })).conv; await awa.ask('block', { user: eve.me, on: true }); ok((await say(eve, d, 'coucou')).err, 'personne bloquée');
  const rev = paul.rev; paul.close(); await pause(50); const late = (await say(me, g, 'pendant ton absence')).msg; await paul.open(); same(paul.hello.d.msgs.map(m => m.id), [late], 'au retour : seulement la différence'); ok(!paul.hello.d.fresh && rev < paul.rev, 'pas de rechargement complet');

  group = 'profil et appareils';
  for (const op of ['own.info', 'own.clean', 'own.open']) ok((await awa.ask(op, { what: 'data' })).err, 'invitée : ' + op); const own = await me.ask('own.info'); ok(own.ok && own.online === false && own.port === port, 'propriétaire : infos du poste'); ok((await me.ask('own.open', { what: '../..' })).err, 'dossier inventé');
  ok((await awa.ask('about', { text: 'x'.repeat(5000) })).err && (await awa.ask('about', { text: {} })).ok !== undefined, 'présentation trop longue'); ok((await awa.ask('photo', { data: 'A'.repeat(60000) })).err, 'photo trop lourde'); ok((await awa.ask('photo', { data: Buffer.from('<html><script>').toString('base64') })).err, 'page déguisée en photo');
  await awa.ask('hide', { on: true }); await pause(100); const on = c => c.events.filter(e => e.t === 'online').at(-1).ids; ok(!on(me).includes(awa.me), 'présence cachée'); same(on(awa).filter(i => i !== awa.me), [], 'et réciproque'); ok(!('hidden' in me.users.get(awa.me)) || !me.users.get(awa.me).hidden, 'le choix lui-même reste privé'); await awa.ask('hide', { on: false });
  ok((await eve.ask('mute', { conv: g, on: true })).err, 'intruse : silence'); await paul.ask('mute', { conv: g, on: true }); await pause(80); ok(paul.convs.get(g).muted && !me.convs.get(g).muted, 'le silence ne regarde que soi'); await paul.ask('mute', { conv: g, on: false });
  const second = await Client.enter(lan, '/api/join', { code: (await awa.ask('device')).code }, 'x'), devs = (await awa.ask('devices')).list; same([second.me, devs.length, devs.filter(x => x.here).length], [awa.me, 2, 1], 'deux appareils'); ok(!JSON.stringify(devs).includes(second.token) && !JSON.stringify(devs).includes(awa.token), 'aucun jeton dans la liste');
  const other = devs.find(x => !x.here).id; ok((await eve.ask('device.off', { device: other })).err, 'intruse : déconnecter l’appareil d’Awa'); ok((await second.ask('devices')).ok, 'toujours connecté'); const cut = Date.now(); await awa.ask('device.off', { device: other }); await second.until(e => e.t === 'bye'); ok(Date.now() - cut < 1500, 'coupé tout de suite'); same((await web(`${lan}/api/file/1/state`, { headers: { Authorization: 'Bearer ' + second.token } })).status, 401, 'jeton mort pour les fichiers aussi');
  same((await eve.ask('files', {})).msgs?.length, 0, 'intruse : aucun fichier listé');

  group = 'fichiers';
  const data = Buffer.alloc(3_000_000); for (let i = 0; i < data.length; i++) data[i] = i * 7 % 251; const auth = c => ({ Authorization: 'Bearer ' + c.token }), F = `${lan}/api/file/`;
  const f = (await awa.ask('file', { conv: g, name: '../../<script>.html', mime: 'text/html', size: data.length })).file, put = (at, part, c = awa) => web(`${F}${f}?at=${at}`, { method: 'PUT', headers: { ...auth(c), 'Content-Length': part.length }, body: part }).then(r => ({ status: r.status, ...JSON.parse(r.body) }));
  same((await put(0, data.subarray(0, 1e6))).have, 1e6, 'premier morceau'); same((await put(0, data.subarray(0, 1e6))).status, 409, 'morceau rejoué'); same((await put(2e6, data.subarray(2e6))).status, 409, 'trou refusé'); same((await put(1e6, data.subarray(0, 100), paul)).status, 404, 'envoi dans le fichier d’un autre');
  same((await put(1e6, Buffer.concat([data.subarray(1e6), Buffer.alloc(10)]))).status, 400, 'plus long qu’annoncé');
  await new Promise(r => { const q = https.request(`${F}${f}?at=1000000`, { method: 'PUT', rejectUnauthorized: false, headers: { ...auth(awa), 'Content-Length': 2e6 } }); q.on('error', () => r()); q.write(data.subarray(1e6, 1.5e6), () => setTimeout(() => { q.destroy(); r(); }, 200)); }); await pause(300);
  const have = JSON.parse((await web(`${F}${f}/state`, { headers: auth(awa) })).body).have; ok(have >= 1e6 && have <= 1.5e6, 'coupure : reprise possible à ' + have); ok((await awa.ask('post', { conv: g, cid: 'inc', kind: 'file', file: f })).err, 'fichier incomplet non publiable'); same((await put(have, data.subarray(have))).done, true, 'fin après reprise');
  { // Réseau mort sans prévenir : l'ancien envoi reste muet, le nouveau prend sa place tout de suite.
    const f2 = (await awa.ask('file', { conv: g, name: 'n', mime: 'x', size: 1e6 })).file, dead = https.request(`${F}${f2}?at=0`, { method: 'PUT', rejectUnauthorized: false, headers: { ...auth(awa), 'Content-Length': 1e6 } }); dead.on('error', () => {}); dead.write(data.subarray(0, 3e5)); await pause(400);
    const t = Date.now(), r = JSON.parse((await web(`${F}${f2}?at=0`, { method: 'PUT', headers: { ...auth(awa), 'Content-Length': 1e6 }, body: data.subarray(0, 1e6) })).body); ok(r.have === 3e5 && Date.now() - t < 3000, 'envoi mort remplacé : ' + JSON.stringify(r)); same(JSON.parse((await web(`${F}${f2}?at=3e5`.replace('3e5', 300000), { method: 'PUT', headers: { ...auth(awa), 'Content-Length': 7e5 }, body: data.subarray(3e5, 1e6) })).body).done, true, 'puis terminé'); dead.destroy(); }
  const fm = await awa.ask('post', { conv: g, cid: 'f1', kind: 'file', file: f }); ok(fm.ok, 'publication ' + fm.err); await pause(100); const got = await web(F + f, { headers: auth(paul) }); ok(got.body.equals(data), 'contenu identique'); ok(/^attachment/.test(got.headers['content-disposition']) && got.headers['content-type'] === 'application/octet-stream' && /sandbox/.test(got.headers['content-security-policy']), 'jamais ouvert comme une page');
  const part = await web(F + f, { headers: { ...auth(paul), Range: 'bytes=100-199' } }); ok(part.status === 206 && part.body.equals(data.subarray(100, 200)), 'lecture partielle'); same((await web(F + f, { headers: { ...auth(paul), Range: 'bytes=9999999-' } })).status, 416, 'plage impossible');
  same((await web(F + f, { headers: auth(eve) })).status, 404, 'intruse : fichier'); same((await web(F + f)).status, 401, 'sans session'); ok((await eve.ask('file.link', { file: f })).err, 'intruse : lien'); ok((await eve.ask('post', { conv: d, cid: 'v', kind: 'file', file: f })).err, 'republier le fichier d’un autre');
  const lk = (await paul.ask('file.link', { file: f })).url; same((await web(lan + lk)).status, 200, 'lien de téléchargement'); same((await web(lan + lk.replace(/file\/\d+/, 'file/' + (f + 1)))).status, 401, 'lien valable pour un seul fichier');
  ok((await awa.ask('file', { conv: g, name: 'x', mime: 'x', size: 0 })).err && (await awa.ask('file', { conv: g, name: 'x', mime: 'x', size: 1e13 })).err, 'tailles absurdes');

  group = 'websocket hostile';
  const hand = (o = L, k = 'dGhlIHNhbXBsZSBub25jZQ==') => `GET /ws HTTP/1.1\r\n${H}Origin: ${o}\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ${k}\r\n\r\n`;
  ok((await raw(hand(), { wait: 300 })).includes('s3pPLMBiTxaQ9kYGzzhZRbK+xOo='), 'réponse de la norme RFC 6455'); same(st(await raw(hand('https://pirate.example'))), 403, 'page étrangère'); same(st(await raw(hand(L, 'court'))), 400, 'clé invalide'); same(st(await raw(hand().replace(/Origin.*\r\n/, ''))), 403, 'sans origine');
  const frame = (op, body, mask = true) => { const n = body.length, h = n < 126 ? [0x80 | op, (mask ? 128 : 0) | n] : [0x80 | op, (mask ? 128 : 0) | 127, 0, 0, 0, 0, ...[24, 16, 8, 0].map(s => n >>> s & 255)]; const k = [1, 2, 3, 4]; return Buffer.concat([Buffer.from(h), ...(mask ? [Buffer.from(k), Buffer.from(body.map((x, i) => x ^ k[i & 3]))] : [body])]); };
  const attack = (buf, first) => new Promise(r => { const s = net.connect(port, '127.0.0.1', () => s.write(hand())); let on = 0; const t = setTimeout(() => { s.destroy(); r('ouvert'); }, 2500); s.on('data', () => { if (!on++) { if (first) s.write(first); s.write(buf); } }).on('close', () => { clearTimeout(t); r('fermé'); }).on('error', () => {}); });
  const login = frame(1, Buffer.from(JSON.stringify({ token: awa.token, since: 0 })));
  for (const [x, w] of [[frame(1, Buffer.from('{}'), false), 'trame non masquée'], [frame(1, Buffer.alloc(70000, 65)), 'message trop long'], [frame(1, Buffer.from('[[[[')), 'JSON cassé'], [frame(1, Buffer.from([0xff, 0xfe])), 'UTF-8 invalide'], [frame(3, Buffer.from('x')), 'code réservé'], [Buffer.from([0x80 | 1, 255, 255, 255, 255, 255, 255, 255, 255, 255]), 'longueur de 2^64'], [frame(9, Buffer.alloc(200)), 'ping géant'], [frame(1, Buffer.from('['.repeat(5000))), 'imbrication profonde']]) same(await attack(x, login), 'fermé', w);
  same(await attack(Buffer.concat(Array.from({ length: 400 }, (_, i) => frame(1, Buffer.from(JSON.stringify({ id: i + 1, op: 'typing', conv: g }))))), login), 'fermé', 'inondation de requêtes');
  ok((await me.ask('nimporte')).err && (await me.ask('post', { conv: 'x', cid: {}, kind: [], text: 5 })).err, 'types inattendus'); ok((await say(me, g, 'toujours là')).ok, 'le nœud a tenu');

  group = 'telegram et discord';
  ok(/^[0-9a-f]{16}$/.test(me.hello.device), 'appareil identifié');
  const pm = (await say(paul, g, 'Rendez-vous **demain** à 9 h')).msg;
  ok((await paul.ask('pin', { msg: pm, on: true })).err, 'épingler : réservé aux administrateurs'); ok((await me.ask('pin', { msg: pm, on: true })).ok, 'administrateur : épingle'); ok((await eve.ask('pin', { msg: pm, on: true })).err, 'intruse : épingle'); await pause(120); same(paul.convs.get(g).pins, [pm], 'épingle vue de tous');
  const pl = (await me.ask('post', { conv: g, cid: 'poll1', kind: 'poll', text: 'Quel jour ?', meta: { opts: ['Lundi', 'Mardi'] } })).msg; ok(pl, 'sondage');
  ok((await me.ask('post', { conv: g, cid: 'poll2', kind: 'poll', text: 'Vide', meta: { opts: ['Seul'] } })).err, 'sondage à une réponse refusé');
  ok((await awa.ask('vote', { msg: pl, opts: [1] })).ok && (await paul.ask('vote', { msg: pl, opts: [1] })).ok, 'votes'); ok((await eve.ask('vote', { msg: pl, opts: [0] })).err, 'intruse : vote'); ok((await awa.ask('vote', { msg: pl, opts: [0, 1] })).err, 'un seul choix');
  await pause(120); same(me.msgs.get(pl).votes, { 1: [awa.me, paul.me].sort((x, y) => x - y) }, 'décompte'); ok((await awa.ask('poll.close', { msg: pl })).err && (await me.ask('poll.close', { msg: pl })).ok, 'seul l’auteur clôt'); ok((await paul.ask('vote', { msg: pl, opts: [0] })).err, 'sondage clos');
  const da = [...awa.convs.values()].find(c => !c.group && !c.secret && c.members.some(m => m.id === me.me)).id, fw = await awa.ask('forward', { msg: pm, convs: [da], cid: 'fw1' }); ok(fw.ok, 'transfert ' + fw.err); await pause(120); same(me.msgs.get(fw.msgs?.[0])?.meta?.fwd, paul.me, 'auteur d’origine indiqué');
  ok((await eve.ask('forward', { msg: pm, convs: [d], cid: 'fw2' })).err, 'intruse : transfert'); same((await awa.ask('forward', { msg: pm, convs: [da], cid: 'fw1' })).msgs, fw.msgs, 'transfert répété : pas de doublon');
  ok((await paul.ask('save', { msg: pm, on: true })).ok, 'enregistrer'); same((await paul.ask('saved')).msgs.map(m => m.id), [pm], 'messages enregistrés'); same((await awa.ask('saved')).msgs, [], 'privés'); ok((await eve.ask('save', { msg: pm, on: true })).err, 'intruse : enregistrer');
  ok((await paul.ask('place', { conv: g, pin: true })).ok, 'épingler la conversation'); await pause(120); ok(paul.convs.get(g).pinned && !me.convs.get(g).pinned, 'rangement personnel');
  ok((await paul.ask('conf', { conv: g, locked: true })).err, 'réglages : administrateurs seulement'); ok((await me.ask('conf', { conv: g, locked: true, about: 'Infos de la famille' })).ok, 'groupe d’annonces');
  ok((await say(paul, g, 'je peux parler ?')).err && (await say(me, g, 'annonce')).ok, 'seuls les administrateurs écrivent'); await me.ask('conf', { conv: g, locked: false });
  ok((await me.ask('conf', { conv: g, ttl: 1 })).err, 'durée impossible'); ok((await me.ask('conf', { conv: g, ttl: 5000 })).ok, 'messages éphémères');
  const eph = (await say(paul, g, 'bientôt effacé')).msg; await pause(150); same(me.msgs.get(eph)?.ttl, 5000, 'durée portée par le message'); await pause(6000); ok(me.msgs.get(eph)?.del && !me.msgs.get(eph)?.text, 'effacé pour tout le monde à l’heure'); await me.ask('conf', { conv: g, ttl: 0 });
  const K1 = 'B'.repeat(86) + '==', K2 = 'C'.repeat(86) + '==', sc = (await me.ask('secret', { user: awa.me, key: K1 })).conv; ok(sc, 'conversation secrète');
  ok((await me.ask('secret', { user: awa.me, key: '<script>' })).err, 'clé invalide'); ok((await say(me, sc, 'e1.AAAA')).err, 'en attente d’acceptation');
  ok((await eve.ask('secret.accept', { conv: sc, key: K2 })).err, 'intruse : accepter'); ok((await awa.ask('secret.accept', { conv: sc, key: K2 })).ok, 'acceptée'); ok((await awa.ask('secret.accept', { conv: sc, key: K2 })).err, 'acceptée une seule fois');
  ok((await say(me, sc, 'e1.AAAA')).ok, 'message chiffré accepté'); ok((await say(phone, sc, 'e1.BBBB')).err, 'autre appareil du même compte refusé'); ok((await me.ask('forward', { msg: pm, convs: [sc], cid: 'fw3' })).err, 'rien ne se transfère dans un secret');
  await pause(120); const sj = me.convs.get(sc); ok(sj.secret && sj.members.every(m => m.key?.length === 88 && /^[0-9a-f]{16}$/.test(m.dev)), 'clés publiques et appareils publiés'); ok(!eve.convs.has(sc), 'invisible des autres');

  group = 'appels';
  same((await me.ask('call.join', { conv: g })).others, [], 'premier arrivé'); const c2 = await awa.ask('call.join', { conv: g }); same(c2.others, [me.peer], 'le deuxième connaît le premier'); await awa.ask('signal', { peer: me.peer, data: { sdp: 'x' } }); same((await me.until(e => e.t === 'signal')).data, { sdp: 'x' }, 'mise en relation'); ok((await eve.ask('signal', { peer: me.peer, data: {} })).err, 'intruse dans l’appel'); await awa.ask('call.leave'); await me.ask('call.leave'); await pause(100); const cm = [...me.msgs.values()].find(m => m.kind === 'call'); ok(cm && !cm.meta.on && cm.meta.ms >= 0, 'durée enregistrée');

  group = 'partage';
  const scan = (await me.ask('share.scan')).services, sp = scan.find(s => s.port === app.page), sa = scan.find(s => s.port === app.api); ok(sp?.kind === 'web' && sp.group && sp.group === sa?.group, 'projet et API détectés ensemble'); ok(sa?.uses.includes(app.db), 'base utilisée par le projet'); ok(!scan.some(s => s.port === port || s.port === port + 1), 'nos propres ports cachés');
  ok((await me.ask('share.start', { port: 5432, conv: g })).err && (await me.ask('share.start', { port, conv: g })).err, 'base et nœud jamais partagés');
  const sh = await me.ask('share.start', { port: app.page, conv: g, name: 'Boutique', also: [port, port + 1, 5432] }); ok(sh.share, 'partage ' + sh.err); const list = (await me.until(e => e.t === 'shares' && e.list.length)).list; same(list[0].allowed, [app.page], 'ports protégés écartés de la demande');
  ok((await eve.ask('share.open', { share: sh.share })).err, 'intruse : partage'); const url = (await paul.ask('share.open', { share: sh.share })).url, G = new URL(url).origin, open = await web(url), ck = open.headers['set-cookie'][0]; ok(/^__Host-ldv-/.test(ck) && /HttpOnly/.test(ck) && /Secure/.test(ck) && /SameSite=Strict/.test(ck), 'cookie protégé'); same((await web(url)).status, 403, 'billet à usage unique'); same((await web(G + '/')).status, 403, 'sans invitation');
  const C = { Cookie: ck.split(';')[0] + '; panier=42' }, pg = await web(G + '/', { headers: C }); ok(pg.status === 200 && pg.body.includes('Boutique Sika') && pg.body.includes('/__ldv/shim.js'), 'page servie avec le script d’aiguillage');
  const seen = app.seen.filter(x => x[0] === 'page').at(-1)[3]; same(seen.cookie, 'panier=42', 'notre cookie n’atteint pas l’application'); same(seen.host, 'localhost:' + app.page, 'l’application se croit en local');
  const big = await web(G + '/gros', { headers: C }); ok(big.body.length === 64 * 65536 && big.body[65536 * 5] === 5, 'réponse en morceaux intacte'); same((await web(G + '/ailleurs', { headers: C })).headers.location, '/', 'redirection ramenée ici');
  same((await web(`${G}/__ldv/p/${app.api}/articles`, { headers: C })).status, 403, 'port inconnu fermé'); same((await me.until(e => e.t === 'shares' && e.list[0]?.wanted.length)).list[0].wanted[0].port, app.api, 'le propriétaire est prévenu'); ok((await me.ask('share.allow', { share: sh.share, port: 5432, on: true })).err && (await me.ask('share.allow', { share: sh.share, port, on: true })).err, 'base et nœud non autorisables'); ok((await awa.ask('share.allow', { share: sh.share, port: app.api, on: true })).err, 'un invité n’autorise rien');
  await me.ask('share.allow', { share: sh.share, port: app.api, on: true }); const api = await web(`${G}/__ldv/p/${app.api}/articles?x=1`, { method: 'POST', headers: { ...C, Origin: G, 'Content-Length': 5 }, body: 'salut' }); same(JSON.parse(api.body), { articles: 3, recu: 'salut' }, 'API reliée'); ok(api.headers['set-cookie'][0].includes(`Path=/__ldv/p/${app.api}/`), 'cookie de l’API rangé à part');
  same((await web(`${G}/__ldv/p/${app.api}/articles`, { method: 'POST', headers: { ...C, Origin: 'https://pirate.example', 'Content-Length': 0 } })).status, 403, 'site étranger agissant pour l’invité');
  for (const p of ['/.env', '/%2eenv', '/%252eenv', '/.git/config', '/src/../.env', '/@fs/C:/secret', '/%40fs/etc/passwd', '/assets/app.js.map', '/a\\..\\.env', `/__ldv/p/${app.api}/.env`]) same(st(await raw(`GET ${p} HTTP/1.1\r\nHost: ${new URL(G).host}\r\nCookie: ${C.Cookie}\r\n\r\n`, { p: +new URL(G).port, host: lanHost, secure: true })), 403, 'fichier du projet ' + p);
  same(st(await raw(`GET / HTTP/1.1\r\nHost: pirate.example\r\nCookie: ${C.Cookie}\r\n\r\n`, { p: +new URL(G).port, host: lanHost, secure: true })), 421, 'autre nom d’hôte');
  const live = await new Promise(r => { const w = new WebSocket(`${G.replace('https', 'wss')}/__ldv/p/${app.api}/direct`, { headers: { ...C, Origin: G } }); w.onmessage = e => { r(e.data); w.close(); }; w.onerror = () => r('erreur'); }); same(live, 'bonjour', 'canal en direct relié');
  same((await web(G + '/__ldv/feedback', { method: 'POST', headers: { ...C, Origin: G }, body: JSON.stringify({ text: 'Le bouton est caché', page: '/panier', screen: '390 × 844' }) })).status, 204, 'signalement'); await pause(150); const fb = [...me.msgs.values()].find(m => m.kind === 'feedback'); same([fb?.text, fb?.from, fb?.meta.page], ['Le bouton est caché', paul.me, '/panier'], 'retour reçu au bon nom');
  await me.ask('group.member', { conv: g, user: paul.me, on: false }); same((await web(G + '/', { headers: C })).status, 403, 'retiré du groupe : accès coupé'); await me.ask('share.stop', { share: sh.share }); ok(await web(G + '/').then(() => false, () => true), 'partage arrêté : port fermé');

  group = 'envoi direct';
  const big2 = path.join(dir, 'gros.bin'); fs.writeFileSync(big2, data); const rx = await me.ask('rx.start'); ok(/#(\w{4}-){3}\w{4}$/.test(rx.ticket), 'ticket'); ok((await me.ask('tx.start', { ticket: rx.ticket, path: big2 })).ok, 'départ'); let s; for (let i = 0; i < 100 && (s = await me.ask('rx.status')).state !== 'asking'; i++) await pause(50); same([s.state, s.offer?.bytes], ['asking', data.length], 'demande affichée avant tout octet'); await me.ask('rx.answer', { yes: true }); for (let i = 0; i < 100 && (s = await me.ask('rx.status')).state !== 'done'; i++) await pause(50); same(s.state, 'done', 'reçu'); ok(fs.readFileSync(path.join(rx.folder, 'gros.bin')).equals(data), 'identique'); ok((await me.ask('tx.start', { ticket: 'x', path: big2 })).err, 'ticket illisible');

  group = 'redémarrage';
  await me.ask('logout', { token: phone.token }); await me.ask('remove', { user: eve.me }); await eve.until(e => e.t === 'bye'); ok(true, ''); const n = me.msgs.size; proc.removeAllListeners('exit'); const gone = new Promise(r => proc.on('exit', r)); proc.kill(); await gone; ok(!fs.readFileSync(path.join(dir, 'journal.jsonl'), 'utf8').includes(me.token), 'aucun jeton en clair sur le disque'); const again = await run(); same(again.print, print, 'même certificat'); const back = await new Client(L, me.token).open(); same(back.msgs.size, n, 'tous les messages retrouvés après arrêt brutal'); ok(await new Client(lan, eve.token).open().then(() => false, () => true), 'compte retiré : session refusée'); ok(await new Client(lan, phone.token).open().then(() => false, () => true), 'appareil déconnecté : session refusée');

  group = 'disque chiffré';
  const jr = fs.readFileSync(path.join(dir, 'journal.jsonl'), 'utf8'); ok(jr.split('\n').filter(Boolean).every(l => l[0] === '~'), 'chaque ligne du journal est chiffrée'); ok(!/Famille|Bonsoir|Nathan|Quel jour/.test(jr), 'aucun texte lisible dans le journal');
  const stored = fs.readdirSync(path.join(dir, 'fichiers')); ok(stored.length > 0 && stored.every(n => n.endsWith('.lfe')), 'fichiers chiffrés : ' + stored.join(' ')); ok(!fs.readFileSync(path.join(dir, 'fichiers', f + '.lfe')).equals(data), 'contenu du fichier illisible sur le disque');

  group = 'essais de code'; let r429 = 0; for (let i = 0; i < 16; i++) if ((await json(lan, '/api/join', { code: 'AAAA-AAAA-AAAA-AAAA' })).status === 429) r429++; ok(r429 >= 3, 'essais limités : ' + r429);
} catch (e) { bad++; console.log(`  ARRÊT [${group}]`, e); }
proc.removeAllListeners('exit'); proc.kill(); app.stop(); await pause(300); fs.rmSync(dir, { recursive: true, force: true, maxRetries: 5 });
console.log(`noeud : ${checks} vérifications, ${bad} échecs`); process.exit(bad ? 1 : 0);
