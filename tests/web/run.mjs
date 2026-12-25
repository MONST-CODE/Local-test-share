// DEVSKY — tests/web/run.mjs — toutes les suites externes, en parallèle.
//
//   node tests/web/run.mjs <DEVSKY.exe> [dossier de captures]
//
// Code 77 d'une suite = outil absent (navigateur) : annoncé, jamais compté réussi.
import { spawn } from 'child_process'; import fs from 'fs'; import { fileURLToPath } from 'url';
const [exe, shots] = process.argv.slice(2); if (!exe) { console.log('Usage: node tests/web/run.mjs <DEVSKY.exe> [captures]'); process.exit(2); }
const one = (name, ...args) => new Promise(done => { const p = spawn(process.execPath, ['--no-warnings', fileURLToPath(new URL(name + '.mjs', import.meta.url)), ...args]); let out = ''; p.stdout.on('data', d => out += d); p.stderr.on('data', d => out += d); p.on('exit', code => { process.stdout.write(out); done({ name, code }); }); });
const view = shots ? [shots] : [], app = /DEVSKY\.exe$/i.test(exe) ? exe : ''; // Windows : la fenêtre et le terminal sont le même programme.
// Deux vagues : les suites à navigateur ne se disputent pas le processeur entre elles.
const all = await Promise.all([one('qr_test'), one('node_test', exe), one('resilience_test', exe), one('status_test', exe, ...view).then(async first => [first, await one('poll_test', exe, ...view)]), one('bad_network_test', exe), one('browser_test', exe, ...view).then(async first => [first, await one('settings_test', exe, ...view), await one('features_test', exe, ...view), ...(process.platform === 'win32' && fs.existsSync(app) ? [await one('window_test', app, ...view)] : [])])]).then(x => x.flat());
const bad = all.filter(x => x.code !== 0 && x.code !== 77), skip = all.filter(x => x.code === 77);
const sum = `externes : ${all.length - bad.length - skip.length} suites réussies, ${skip.length} ignorées, ${bad.length} échecs` + (bad.length ? ' : ' + bad.map(x => x.name).join(', ') : '') + (skip.length ? ' ; ignorées : ' + skip.map(x => x.name).join(', ') : '');
console.log(sum); if (process.env.GITHUB_ACTIONS) console.log('::notice title=Messagerie::' + sum); process.exit(bad.length ? 1 : 0);
