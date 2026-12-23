// LDEVLINK237 — tests/web/window_test.mjs — l'application Windows, de l'ouverture à l'arrêt.
//
//   node tests/web/window_test.mjs <ldevlink237-app.exe> [dossier de captures]
//
// WebView2 accepte ses options de débogage par une variable d'environnement prévue
// par Microsoft : l'application n'a donc aucune porte dérobée pour les essais.
import { spawn } from 'child_process'; import fs from 'fs'; import os from 'os'; import path from 'path'; import { drive } from './drive.mjs'; import { Client } from './client.mjs';
const exe = path.resolve(process.argv[2] || ''), shots = process.argv[3]; if (process.platform !== 'win32' || !fs.existsSync(exe)) { console.log('fenêtre Windows absente : SKIP'); process.exit(77); }
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'ldv-win-')), data = path.join(tmp, 'données é'), port = 30000 + (process.pid % 900) * 2, pause = ms => new Promise(r => setTimeout(r, ms)), profile = path.join(data, 'fenetre', 'EBWebView');
let checks = 0, bad = 0, step = '', proc, me; const ok = (x, w) => { checks++; if (!x) { bad++; console.log(`  ECHEC [${step}] ${w}`); } return x; }, begin = s => { step = s; }, t0 = Date.now();
setTimeout(() => { console.log(`  BLOQUÉ dans [${step}]`); proc?.kill(); process.exit(1); }, 80000).unref();
const env = { ...process.env, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: '--remote-debugging-port=0 --mute-audio' }, launch = (...x) => spawn(exe, ['--donnees', data, '--port', String(port), '--adresse', '127.0.0.1', ...x], { env, stdio: 'ignore' });
const over = (p, ms) => Promise.race([p.exitCode !== null ? p.exitCode : new Promise(r => p.on('exit', r)), pause(ms).then(() => 'encore ouvert')]);
const page = async () => { const d = await drive(profile, shots); for (let i = 0; i < 100 && !d.targets.some(t => t.type === 'page'); i++) await pause(50); return Object.assign(await d.Page.open(null, null, 1180, 780, d.targets.find(t => t.type === 'page').targetId), { all: d }); };
try {
  begin('ouverture'); proc = launch('--cache'); me = await page(); await me.text('Bienvenue'); console.log('  moteur ' + /Edg\/[\d.]+/.exec(await me.js('navigator.userAgent')) + ', lien au premier départ : ' + await me.js('typeof window.chrome?.webview')); ok(await me.js('document.hidden'), 'démarre rangée');
  begin('deuxième ouverture'); ok(await over(launch(), 8000) === 0, 'la deuxième se retire'); await me.see('!document.hidden'); ok(true, 'la première se montre');
  await pause(700); // une fenêtre qui vient d'apparaître reçoit d'abord le clavier : personne ne tape dans ces millisecondes.
  begin('compte'); await me.type('input', 'Nathan'); await me.key('Enter'); await me.text('Ton groupe est prêt'); ok(!(await me.js('location.href')).includes('#'), 'secret effacé'); await me.shot('40-application-windows');
  await me.js(`window.sent=[];const w=chrome.webview,p=w.postMessage.bind(w);try{w.postMessage=m=>{sent.push(m);if(m.t!=='notify')p(m)}}catch{}`);
  await me.click('Inviter quelqu’un'); await me.text('Copier le lien'); const code = await me.js(`document.querySelector('.ticket').innerText`); await me.key('Escape');
  const lan = `https://127.0.0.1:${port + 1}`, awa = await Client.enter(lan, '/api/join', { code }, 'Awa'), conv = [...awa.convs.keys()][0];
  begin('alerte'); await me.js(`document.hasFocus=()=>false`); await awa.ask('post', { conv, cid: 'a1', kind: 'text', text: 'Tu es là ?' }); await me.see(`window.sent.some(m=>m.t==='notify'&&m.head==='Awa'&&m.body.includes('Tu es là')&&m.conv===${conv})`); ok(true, 'alerte transmise à Windows'); await me.see(`window.sent.some(m=>m.t==='unread')`); ok(true, 'compteur transmis');
  begin('paramètres'); await me.click('Paramètres et profil', '.self'); await me.click('Appareils', '.list .row'); await me.text('Application sur Windows'); ok(!(await me.js(`document.querySelector('.page').innerText`)).includes('Se déconnecter ici'), 'l’ordinateur hôte ne se déconnecte pas de lui-même');
  await me.click('Apparence', '.list .row'); await me.click('Sombre', '[role=radio]'); await me.see(`window.sent.some(m=>m.t==='theme'&&m.dark)`); ok(true, 'barre de titre prévenue du thème'); await me.shot('41-application-sombre');
  begin('sorties'); await me.js(`location.href='file:///C:/Windows/win.ini'`).catch(() => {}); await pause(300); ok((await me.js('location.origin')) === `http://127.0.0.1:${port}`, 'aucun fichier local ne remplace la page'); ok(await me.js(`window.open('file:///C:/Windows/win.ini')===null`), 'pas de fenêtre vers un fichier');
  const errs = me.errors.filter(e => !e.includes('win.ini')); ok(!errs.length, 'erreurs de la page : ' + errs.slice(0, 3).join(' | '));
  begin('arrêt'); awa.close(); launch('--fermer'); ok(await over(proc, 10000) === 0, 'arrêt demandé et propre'); ok(/^-?\d+ -?\d+ -?\d+ -?\d+ [01] 1/.test(fs.readFileSync(path.join(data, 'fenetre.txt'), 'utf8')), 'place et thème retenus');
  begin('retour'); await pause(600); fs.rmSync(path.join(profile, 'DevToolsActivePort'), { force: true }); proc = launch('--cache'); me = await page(); await me.see(`document.querySelector('.row')&&document.body.innerText.includes('Awa')`); ok(await me.js(`document.documentElement.dataset.theme`) === 'dark', 'compte et thème retrouvés'); ok(await me.js(`localStorage.getItem('ldv.token')?.length`) === 64, 'même session');
  const link = `typeof window.chrome+' '+typeof window.chrome?.webview`, early = await me.js(link); if (early !== 'object object') console.log('  lien avec la fenêtre, à l’ouverture : ' + early); await me.see(`!!window.chrome?.webview`, 6000).catch(() => {}); const healed = path.join(data, 'fenetre-lien.txt'); if (fs.existsSync(healed)) console.log('  réparation : ' + fs.readFileSync(healed, 'utf8').trim().split('\n').join(' ; ')); ok(await me.js(link) === 'object object', 'lien avec la fenêtre après réouverture : ' + await me.js(link));
  launch('--fermer'); ok(await over(proc, 10000) === 0, 'deuxième arrêt');
} catch (e) { bad++; console.log(`  ARRÊT [${step}] ${e.message}`); try { console.log('  page :', await me.js(`location.href+' '+document.hidden+' '+document.body.innerText.slice(0,300)`), me.errors.slice(0, 3)); await me.shot('echec-fenetre'); } catch { /* fermée */ } }
if (proc.exitCode === null) proc.kill(); await pause(800); try { fs.rmSync(tmp, { recursive: true, force: true, maxRetries: 8, retryDelay: 250 }); } catch { /* moteur encore en cours de fermeture */ }
console.log(`fenêtre : ${checks} vérifications, ${bad} échecs, ${Math.round((Date.now() - t0) / 1000)} s`); process.exit(bad ? 1 : 0);
