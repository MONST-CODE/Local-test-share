// DEVSKY — tests/web/features_test.mjs — les fonctions inspirées de Telegram et
// Discord, dans un vrai navigateur : mise en forme, sondage, épingle, transfert,
// messages enregistrés, et une conversation secrète réellement chiffrée par WebCrypto.
//
//   node tests/web/features_test.mjs <DEVSKY.exe> [dossier de captures]
import { spawn, spawnSync } from 'child_process'; import fs from 'fs'; import os from 'os'; import path from 'path'; import { drive, contrast, named } from './drive.mjs'; import { Client } from './client.mjs';
const exe = path.resolve(process.argv[2]), shots = process.argv[3], tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'ldv-feat-')), port = 27000 + (process.pid % 900) * 2, pause = ms => new Promise(r => setTimeout(r, ms));
const browser = process.env.BROWSER_EXE || ['C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe', 'C:/Program Files/Google/Chrome/Application/chrome.exe', '/usr/bin/google-chrome', '/usr/bin/chromium'].find(p => fs.existsSync(p));
if (!browser) { console.log('navigateur absent : SKIP'); process.exit(77); }
let checks = 0, bad = 0, step = '', proc, edge; const t0 = Date.now();
const closeAll = () => { if (edge) process.platform === 'win32' ? spawnSync('taskkill', ['/PID', String(edge.pid), '/T', '/F']) : edge.kill(); };
const ok = (x, w) => { checks++; if (!x) { bad++; console.log(`  ECHEC [${step}] ${w}`); } return x; };
setTimeout(() => { console.log(`  BLOQUÉ dans [${step}]`); proc?.kill(); closeAll(); process.exit(1); }, 90000).unref();
const run = () => new Promise((yes, no) => { proc = spawn(exe, ['--donnees', path.join(tmp, 'd'), '--port', String(port), '--adresse', '127.0.0.1', '--sans-navigateur', ...(process.env.LDV_WEB ? ['--web', process.env.LDV_WEB] : [])]); let o = ''; proc.stdout.on('data', d => { o += d; if (o.includes('Ctrl+C')) yes({ link: /(http:\S+#o=\w+)/.exec(o)[1], lan: /(https:\S+)/.exec(o)?.[1] }); }); proc.on('error', no); });
edge = spawn(browser, ['--headless=new', '--remote-debugging-port=0', '--user-data-dir=' + path.join(tmp, 'p'), '--ignore-certificate-errors', '--no-first-run', '--disable-gpu', '--mute-audio', '--blink-settings=primaryHoverType=2,availableHoverTypes=2,primaryPointerType=4,availablePointerTypes=4', 'about:blank'], { stdio: 'ignore' });
const { cmd, pages, Page } = await drive(path.join(tmp, 'p'), shots);
const last = `[...document.querySelectorAll('.m .bub')].at(-1)`;
try {
  const { link, lan } = await run(), A = (await cmd('Target.createBrowserContext')).browserContextId, B = (await cmd('Target.createBrowserContext')).browserContextId;
  step = 'entrée'; const me = await Page.open(A, link); await me.text('Bienvenue'); await me.type('input', 'Nathan'); await me.key('Enter'); await me.text('Ton groupe est prêt');
  await me.click('Inviter quelqu’un'); await me.text('Copier le lien'); const code = await me.js(`document.querySelector('.ticket').innerText`); await me.key('Escape');
  const awa = await Page.open(B, `${lan}/#i=${code}`); await awa.text('Bienvenue'); await awa.type('input', 'Awa'); await awa.key('Enter'); await awa.click('N', '.row'); await awa.text('Dis bonjour à');
  await me.click('A', '.row');

  step = 'mise en forme';
  await me.type('textarea', '**gras** __penché__ ~~barré~~ `code` ||caché|| @awa\n> une citation'); await me.key('Enter');
  await awa.see(`(()=>{const b=${last};return b&&b.querySelector('b')?.innerText==='gras'&&b.querySelector('i')?.innerText==='penché'&&b.querySelector('s')&&b.querySelector('code')?.innerText==='code'&&b.querySelector('.bq')?.innerText==='une citation'})()`);
  ok(await awa.js(`(()=>{const s=${last}.querySelector('.spoil');const hid=getComputedStyle(s).color==='rgba(0, 0, 0, 0)';s.click();return hid})()`), 'texte caché jusqu’au toucher');
  ok(await awa.js(`!!${last}.querySelector('.at.me')`), 'sa propre mention mise en valeur'); ok(await awa.js(`!document.querySelector('.bub script,.bub img[onerror]')`), 'aucun HTML interprété');
  ok(await awa.js(`[...document.querySelectorAll('.row')].some(r=>r.innerText.includes('gras penché'))`), 'aperçu sans les signes de mise en forme');

  step = 'sondage';
  await me.click('Joindre'); await me.click('Sondage'); await me.text('Nouveau sondage');
  await me.js(`(()=>{const d=document.querySelector('dialog[open]'),t=[...d.querySelectorAll('input[type=text]')];const set=(e,v)=>{e.value=v};set(t[0],'On se voit quand ?');set(t[1],'Samedi');set(t[2],'Dimanche');return 1})()`); await me.click('Envoyer le sondage');
  await awa.see(`!!document.querySelector('.poll')`); await awa.shot('30-sondage'); await awa.js(`[...document.querySelectorAll('.poll .opt')].find(b=>b.innerText.includes('Dimanche')).click()`);
  await me.see(`document.querySelector('.poll small')?.innerText.includes('1 votant')`); ok(!(await me.js(`document.querySelector('.poll').innerText.includes('%')`)), 'résultats cachés avant d’avoir voté');
  await me.js(`[...document.querySelectorAll('.poll .opt')].find(b=>b.innerText.includes('Samedi')).click()`); await me.see(`[...document.querySelectorAll('.poll .opt')].find(b=>b.innerText.includes('Dimanche'))?.innerText.includes('50 %')`); ok(true, 'votes comptés des deux côtés');

  step = 'épingle et favoris';
  await me.js(`[...document.querySelectorAll('.m .bub')].find(b=>b.innerText.includes('gras')).querySelector('.act').click()`); await me.click('Épingler');
  await awa.see(`!document.querySelector('.pinbar').hidden&&document.querySelector('.pinbar').innerText.includes('gras')`); ok(true, 'bandeau épinglé chez l’autre'); await awa.shot('31-epingle');
  await awa.js(`${last}.querySelector('.act').click()`); await awa.click('Enregistrer'); 
  await awa.click('Nouvelle conversation'); await awa.click('Messages enregistrés'); await awa.see(`document.querySelector('dialog[open]')?.innerText.includes('On se voit quand')`); ok(true, 'messages enregistrés'); await awa.key('Escape');

  step = 'conversation secrète';
  await me.click('Nouvelle conversation'); await me.click('Conversation secrète'); await me.click('A', 'dialog[open] .row');
  await me.text('En attente : Awa'); await awa.see(`!!document.querySelector('.row .lk')`); await awa.js(`document.querySelector('.row .lk').closest('.row').click()`);
  await awa.text('te propose une conversation secrète'); await awa.shot('32-invitation-secrete'); await awa.click('Ouvrir ici');
  await me.see(`!document.querySelector('.compose').hidden`); const secret = 'Le code du coffre est 4512'; await me.type('textarea', secret); await me.key('Enter');
  await awa.text(secret); ok(true, 'déchiffré chez l’autre'); await awa.shot('33-secrete');
  const raw = new Client(lan, await awa.js(`localStorage.getItem('ldv.token')`)); await raw.open(); const sealed = [...raw.msgs.values()].find(m => raw.convs.get(m.conv)?.secret && m.kind === 'text'); raw.close();
  ok(sealed?.text?.startsWith('e1.') && !sealed.text.includes('4512'), 'le nœud ne détient que du chiffré : ' + sealed?.text?.slice(0, 20));
  const fp = async p => { await p.click('Plus'); await p.click('Vérifier le chiffrement'); const t = await p.see(`document.querySelector('dialog[open] .fp')?.innerText`); await p.key('Escape'); await p.key('Escape'); return t; };
  const f1 = await fp(me), f2 = await fp(awa); ok(f1 && f1 === f2, `même empreinte des deux côtés : ${f1} / ${f2}`);
  ok(await awa.js(`!localStorage.getItem('ldv.queue')?.includes('4512')`), 'rien de lisible gardé sur l’appareil');
  await awa.js(`${last}.querySelector('.act').click()`); await awa.see(`document.querySelector('dialog[open]')`); ok(!(await awa.js(`document.querySelector('dialog[open]').innerText.includes('Transférer')`)), 'un message secret ne se transfère pas'); await awa.key('Escape');

  step = 'présentation';
  for (const dark of [0, 1]) { await awa.size(1280, 800, dark); await pause(150); const c = await awa.js(contrast); ok(!c.length, 'contraste ' + (dark ? 'sombre' : 'clair') + ' : ' + [...new Set(c)].join(' ; ')); }
  await awa.size(390, 844, 0); await pause(150); ok(await awa.js(`document.documentElement.scrollWidth<=innerWidth`), 'rien ne dépasse sur téléphone'); ok(!(await awa.js(named)).length, 'chaque commande a un nom');
  for (const [p, n] of [[me, 'hôte'], [awa, 'invitée']]) ok(!p.errors.length, `erreurs chez ${n} : ` + p.errors.slice(0, 4).join(' | '));
} catch (e) { bad++; console.log(`  ARRÊT [${step}] ${e.message}`); if (shots) for (const p of pages.values()) try { await p.shot('echec-' + p.target.slice(0, 4)); } catch { /* fermé */ } for (const p of pages.values()) if (p.errors.length) console.log('   ', p.errors.slice(0, 5)); }
proc?.kill(); try { await cmd('Browser.close'); } catch { closeAll(); } await pause(500); closeAll(); try { fs.rmSync(tmp, { recursive: true, force: true, maxRetries: 8, retryDelay: 200 }); } catch { /* profil verrouillé */ }
console.log(`${Math.round((Date.now() - t0) / 1000)} s`); console.log(`fonctions : ${checks} vérifications, ${bad} échecs`); process.exit(bad ? 1 : 0);
