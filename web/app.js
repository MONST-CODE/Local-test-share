// DEVSKY — web/app.js — l'application : volet Messages et volet Code.
import { h, icon, ib, btn, logo, initials, size, clock, hour, day, sameDay, uid, toast, copy, dialog, rich, plain, paint, qr } from './kit.js';
import { Link, post, token, setToken, economy, upload, blobUrl, cached, bytes, face, pref } from './net.js';

const $app = document.getElementById('app');
const S = { me: 0, owner: false, users: new Map(), convs: new Map(), msgs: new Map(), blocked: new Set(), online: new Set(), typing: new Map(), calls: new Map(), shares: [],
  tab: 'chat', open: 0, page: '', filter: 'all', find: '', reply: null, edit: null, drafts: new Map(), queue: JSON.parse(localStorage.getItem('ldv.queue') || '[]'), status: new Map(), ups: [], full: new Set(), shown: new Set(), saved: new Set(), mark: null };
const link = new Link(); let call = null, ui = null;
const me = () => S.users.get(S.me);
const user = id => S.users.get(id) || { id, name: 'Quelqu’un', color: 7 };
const other = c => c.group ? null : user(c.members.find(m => m.id !== S.me)?.id);
const title = c => c.group ? c.title : other(c).name;
// Modules chargés au premier usage : l'arrivée sur la messagerie reste légère.
let secMod, moreMod; const sec = () => secMod ??= import('./secret.js');
const more = () => moreMod ??= import('./more.js').then(m => m.make({ S, run, link, user, title, gist, go, jump, enqueue, avu, avc, recent, sec }));
const later = (f, ...a) => () => more().then(m => m[f](...a), () => toast('Pas de connexion. Réessaie au retour du réseau.'));
// Fenêtres ouvertes au clic : chargées au premier usage (web/menus.js).
let menuMod; const menus = () => menuMod ??= import('./menus.js').then(m => m.make({ S, run, link, user, title, plural, gist, jump, avu, later, secretWith, dial, shareTo, people, me, relink, other, replyTo, save, editMsg, invite, group, wait }));
const menu = (f, ...a) => menus().then(m => m[f](...a), () => toast('Pas de connexion. Réessaie au retour du réseau.'));
const details = id => menu('details', id), actions = m => menu('actions', m), compose = () => menu('compose');
const firstName = u => u.name.toLowerCase().split(' ')[0];
const color = c => c.group ? c.id % 8 : other(c).color;
const list = id => { if (!S.msgs.has(id)) S.msgs.set(id, new Map()); return S.msgs.get(id); };
const sorted = id => [...list(id).values()].sort((a, b) => a.id - b.id);
const av = (name, c, cls = '', on, photo) => { const u = photo && face(photo, () => { draw(); sect?.refresh?.(); }); return h('.av', { class: `c${c} ${cls} ${on ? 'on' : ''}`, 'aria-hidden': 'true' }, initials(name), u && h('img', { src: u, alt: '', decoding: 'sync', draggable: false })); };
const avu = (u, cls, on) => av(u.name, u.color, cls, on, u.photo), avc = (c, cls, on) => c.group ? av(title(c), color(c), cls, on) : avu(other(c), cls, on);
const plural = (n, one, many) => n + ' ' + (n > 1 ? many : one);
const run = async (op, body, good) => { const r = await link.ask(op, body); if (r.err) toast(r.err); else if (good) toast(good); return r; };
const saveQueue = () => localStorage.setItem('ldv.queue', JSON.stringify(S.queue));

// ---- entrée -----------------------------------------------------------------
const gate = (head, text, form) => $app.replaceChildren(h('main.gate', null, h(form ? 'form' : 'section', form ? { onsubmit: form.submit } : null, h('.brand', null, logo(), 'DEVSKY'), h('h1', null, head), h('p.lead', null, text), form?.fields)));
const ask = (path, body, head, text) => {
  const name = h('input', { type: 'text', id: 'nm', maxLength: 48, autocomplete: 'name', required: true, placeholder: 'Awa, Papa, Boris T…' }), err = h('p.warn', { role: 'alert' }), go = h('button.btn', null, 'Continuer');
  gate(head, text, { fields: [h('label.f', null, 'Ton prénom ou ton surnom', name), err, go], submit: async e => {
    e.preventDefault(); go.disabled = true; err.textContent = ''; const r = await post(path, { ...body, name: name.value }); go.disabled = false;
    if (r.token) enter(r.token); else { err.textContent = r.err || 'Réessaie.'; name.focus(); }
  } }); name.focus();
};
const enter = t => { setToken(t); history.replaceState(null, '', '/'); start(); };
const manual = why => {
  const code = h('input', { type: 'text', autocomplete: 'off', autocapitalize: 'characters', spellcheck: 'false', required: true, placeholder: 'XXXX-XXXX-XXXX-XXXX', maxLength: 24 }), err = h('p.warn', { role: 'alert' }, why || '');
  gate('Entre ton code d’invitation', 'La personne qui t’invite le voit sous son code QR. Tu peux aussi scanner ce code QR avec l’appareil photo.', { fields: [h('label.f', null, 'Code', code), err, h('button.btn', null, 'Continuer'), host() && btn('Ouvrir mon compte sur cet ordinateur', () => host().postMessage({ t: 'home' }), 'q')], submit: e => { e.preventDefault(); join(code.value); } }); code.focus();
};
const join = async code => {
  const r = await post('/api/join', { code }); if (r.token) return enter(r.token);
  if (r.need) return ask('/api/join', { code }, 'Bienvenue', 'Choisis le nom que les autres verront. Pas de numéro ni de mot de passe.');
  manual(r.err);
};
const claim = async once => { const r = await post('/api/claim', { once }); if (r.token) return enter(r.token); if (r.need) return ask('/api/claim', { once }, 'Bienvenue', 'Cet ordinateur va héberger ta messagerie. Choisis le nom que tes proches et ton équipe verront.'); manual(r.err); };
const boot = async () => {
  const m = /^#(o|i)=(.+)$/.exec(location.hash);
  if (m) history.replaceState(null, '', '/'); // le secret ne reste pas dans la barre d'adresse.
  if (token()) { if (m?.[1] === 'o') S.once = m[2]; start(); if (m?.[1] === 'i') toast('Tu es déjà connecté sur cet appareil.'); return; }
  if (m?.[1] === 'i') return join(m[2]);
  if (m?.[1] === 'o') return claim(m[2]);
  manual();
};

addEventListener('hashchange', () => { if (location.hash.length > 3) { if (token()) history.replaceState(null, '', '/'); else boot(); } });

// ---- événements du nœud --------------------------------------------------------
const absorb = d => {
  if (d.fresh) { S.status.clear(); S.msgs.clear(); S.full.clear(); S.shown.clear(); }
  for (const u of d.users) S.users.set(u.id, u);
  S.blocked = new Set(d.blocked); S.hidden = !!d.hidden; if (d.saved) S.saved = new Set(d.saved);
  for (const c of d.convs) S.convs.set(c.id, c);
  if (d.status) told(d.status);
  const ids = new Set(d.ids); for (const id of S.convs.keys()) if (!ids.has(id)) { S.convs.delete(id); S.msgs.delete(id); if (S.open === id) S.open = 0; }
  for (const m of d.msgs) {
    const l = list(m.conv), fresh = !l.has(m.id); l.set(m.id, m); if (m.del) S.shown.delete(m.id);
    if (m.from === S.me && m.cid) { const n = S.queue.length; S.queue = S.queue.filter(q => q.cid !== m.cid); if (S.queue.length !== n) saveQueue(); }
    if (fresh && !d.fresh && m.from !== S.me) { S.typing.get(m.conv)?.delete(m.from); notify(m); }
  }
};
// Statuts : `left` est compté par le nœud, l'horloge du téléphone peut être fausse.
const told = l => { for (const s of l) if (s.del) S.status.delete(s.id); else S.status.set(s.id, { ...s, text: s.text || '', until: Date.now() + s.left }); S.look?.(); };
const statusOf = id => [...S.status.values()].filter(s => s.user === id && s.until > Date.now()).sort((a, b) => a.id - b.id);
let story = null; const stories = (f, ...a) => (story ? Promise.resolve() : import('./status.js').then(m => { story = m.makeStatus({ S, link, run, user, people, face: avu, shrink, enqueue, redraw: () => draw(), of: statusOf }); })).then(() => story[f](...a), () => toast('Pas de connexion. Réessaie au retour du réseau.'));
const drawStatus = () => {
  const by = [...new Set([...S.status.values()].map(s => s.user))].filter(i => i !== S.me && !user(i).gone && statusOf(i).length).map(i => [i, statusOf(i)]), fresh = l => l.some(s => !s.seen); by.sort((a, b) => fresh(b[1]) - fresh(a[1]) || b[1].at(-1).id - a[1].at(-1).id);
  const mine = statusOf(S.me), u = me(), key = JSON.stringify([u, mine.length, by.map(([i, l]) => [user(i), l.length, fresh(l)])]) + (u.photo ? !!face(u.photo, () => draw()) : '') + by.map(([i]) => user(i).photo ? !!face(user(i).photo, () => draw()) : ''); if (ui.stKey === key) return; ui.stKey = key;
  const one = (i, label, name, cls, f, extra) => h('button', { type: 'button', 'aria-label': label, onclick: f }, h('span', { class: 'ringed ' + cls }, avu(user(i)), extra), h('span.ell', null, name)), order = by.map(x => x[0]), x = ui.status.scrollLeft;
  ui.status.replaceChildren(one(S.me, mine.length ? 'Voir mon statut' : 'Publier un statut', 'Mon statut', mine.length ? 'old' : '', () => mine.length ? stories('view', [S.me], S.me) : stories('make'), !mine.length && h('i.add', null, icon('plus'))), ...(mine.length ? [h('button', { type: 'button', 'aria-label': 'Publier un autre statut', onclick: () => stories('make') }, h('span.ringed', null, h('span.av.more', null, icon('plus'))), h('span.ell', null, 'Ajouter'))] : []),
    ...by.map(([i, l]) => one(i, `Statut de ${user(i).name}, ${fresh(l) ? 'nouveau' : 'déjà vu'}`, user(i).name, fresh(l) ? 'new' : 'old', () => stories('view', order, i)))); ui.status.scrollLeft = x;
};
const notify = m => {
  const c = S.convs.get(m.conv), away = document.hidden || !document.hasFocus(), named = !c?.secret && m.text?.toLowerCase().includes('@' + firstName(me()));
  // Une mention passe le silence de la conversation, jamais « Ne pas déranger ».
  if (!c || (c.muted && !named) || pref('dnd', false) || m.kind === 'call' || m.kind === 'info' || m.del) return;
  if (pref('sound') && (away || S.open !== m.conv || S.tab !== 'chat')) chime();
  if (away) alertUser(title(c), !pref('peek') ? 'Nouveau message' : c.secret ? 'Message secret' : (named ? 'T’a mentionné : ' : '') + preview(m), m.conv);
};
// L'application Windows affiche l'alerte elle-même ; un navigateur demande l'accord.
// Le lien avec la fenêtre Windows peut arriver après la page : on le cherche à chaque usage.
const host = () => { const w = window.chrome?.webview; if (w && !host.on) { host.on = true; w.addEventListener('message', e => { if (e.data?.t === 'open' && ui && S.convs.has(e.data.conv)) go(e.data.conv); }); ldvLook(); } return w; };
const alertUser = (head, body, conv) => {
  if (!pref('alert')) return; if (host()) return host().postMessage({ t: 'notify', head, body: body.slice(0, 200), conv });
  if (!('Notification' in window) || Notification.permission !== 'granted') return;
  try { const n = new Notification(head, { body, tag: 'c' + conv, icon: '/icon.svg' }); n.onclick = () => { focus(); go(conv); n.close(); }; } catch { /* certains téléphones le refusent hors d'une application installée */ }
};
let audio, rang = 0; const chime = () => {
  if (Date.now() - rang < 1500) return; rang = Date.now(); // une rafale ne sonne qu'une fois.
  try { audio ??= new AudioContext(); audio.resume?.(); const t = audio.currentTime + .02; for (const [f, d] of [[660, 0], [880, .09]]) { const o = audio.createOscillator(), g = audio.createGain(); o.frequency.value = f; g.gain.setValueAtTime(0, t + d); g.gain.linearRampToValueAtTime(.12, t + d + .012); g.gain.exponentialRampToValueAtTime(.0001, t + d + .22); o.connect(g).connect(audio.destination); o.start(t + d); o.stop(t + d + .25); } } catch { /* son indisponible */ }
};
link.addEventListener('event', ({ detail: e }) => {
  if (e.t === 'hello') { S.me = e.me; S.owner = e.owner; S.peer = e.peer; S.device = e.device; S.print = e.print; S.version = e.version; S.shares = e.shares || []; absorb(e.d); S.calls.clear(); e.calls.forEach(c => S.calls.set(c.conv, c)); if (call && !e.calls.some(c => c.peers.some(p => p.peer === e.peer))) call.end(true); if (!ui) { build(); setTimeout(() => menus().catch(() => {}), 800); } draw(); flush(); if (e.note && !S.noted) { S.noted = true; toast(e.note); } return; }
  if (e.t === 'net') { toast(!e.lan ? 'Réseau perdu. L’application marche sur cet ordinateur en attendant.' : e.moved ? 'Nouveau réseau : l’adresse a changé. Donne un nouveau lien à tes proches depuis leur conversation.' : 'Réseau retrouvé.'); S.tick?.(); return; }
  if (e.t === 'saved') { if (e.asked) toast(e.ok ? 'Sauvegarde terminée et vérifiée' : 'La sauvegarde a échoué'); S.tick?.(); return; }
  if (e.t === 'statuses') { S.status.clear(); told(e.list); draw(); return; }
  if (e.t === 'sync') { absorb(e.d); draw(); return; }
  if (e.t === 'down') { S.online.clear(); draw(); return; }
  if (e.t === 'bye') { link.close(); setToken(null); S.queue = []; saveQueue(); call?.end(true); ui = null; if (S.once) { const o = S.once; S.once = null; return claim(o); } manual(e.why === 'removed' ? 'Ton compte a été retiré de ce groupe.' : 'Ta session a expiré sur cet appareil. Demande une nouvelle invitation.'); return; }
  if (e.t === 'online') { S.online = new Set(e.ids); draw(); return; }
  if (e.t === 'typing') { if (!S.typing.has(e.conv)) S.typing.set(e.conv, new Map()); const t = S.typing.get(e.conv); clearTimeout(t.get(e.user)); t.set(e.user, setTimeout(() => { t.delete(e.user); drawTyping(); drawSide(); }, 5000)); drawTyping(); drawSide(); return; }
  if (e.t === 'shares') { S.shares = e.list; for (const s of e.list) for (const w of s.wanted) if (!w.data && !S.shown.has(s.id + ':' + w.port)) { S.shown.add(s.id + ':' + w.port); if (S.tab !== 'code' || S.page !== 'apps') toast(`« ${s.name} » a besoin du port ${w.port}. Ouvre Code pour l’autoriser.`); } draw(); return; }
  if (e.t === 'call') { if (e.peers.length) S.calls.set(e.conv, e); else S.calls.delete(e.conv); if (call?.conv === e.conv) call.members(e.peers.filter(p => p.peer !== S.peer)); ring(e); draw(); return; }
  if (e.t === 'signal') call?.signal(e.peer, e.data);
});
addEventListener('online', () => link.retry()); addEventListener('focus', () => { if (!link.up && token()) link.retry(); if (ui) markRead(); });
document.addEventListener('visibilitychange', () => { if (!document.hidden && token()) { if (!link.up) link.retry(); if (ui) markRead(); } });
const start = () => { $app.replaceChildren(h('p.boot', { role: 'status' }, 'Connexion à ton groupe…')); ui = null; link.rev = 0; link.open(); };

// Les textes écrits sans réseau partent au retour, dans l'ordre, une seule fois.
// Jusqu'à 16 messages en vol : sur un réseau lent, attendre chaque accusé coûterait
// une seconde par message. Le nœud les traite dans l'ordre et reconnaît un renvoi.
const flying = new Set();
const flush = () => {
  for (const q of S.queue) {
    if (flying.size >= 16) break;
    if (q.err || flying.has(q.cid)) continue;
    flying.add(q.cid);
    link.ask('post', q).then(r => {
      flying.delete(q.cid); if (r.cut) return;
      if (r.err) q.err = r.err; else S.queue = S.queue.filter(x => x.cid !== q.cid);
      saveQueue(); draw(); flush();
    });
  }
};
const enqueue = m => { S.queue.push({ cid: uid(), at: Date.now(), ...m }); saveQueue(); draw(true); flush(); };

// ---- structure ------------------------------------------------------------------
const build = () => {
  ui = { list: h('.scroll.list'), status: h('.stories', { role: 'group', 'aria-label': 'Statuts' }), filters: h('.chips', { role: 'group', 'aria-label': 'Filtrer' }), net: h('.net', { role: 'status', hidden: true }, icon('net'), 'Pas de connexion. Tes messages partiront au retour.'), main: h('main.main') };
  ui.seg = [['chat', 'Messages'], ['code', 'Code']].map(([k, t]) => h('button', { type: 'button', role: 'tab', onclick: () => tab(k) }, icon(k), t, h('span.pill', { hidden: true })));
  ui.find = h('input', { type: 'search', placeholder: 'Rechercher', 'aria-label': 'Rechercher une conversation ou un message', oninput: () => { S.find = ui.find.value; find(); } });
  ui.self = h('button.self', { type: 'button', 'aria-label': 'Paramètres et profil', onclick: () => tab('set') });
  ui.finder = h('.find', null, icon('find'), ui.find);
  ui.shell = h('.shell', null, h('nav.side', { 'aria-label': 'Navigation' }, h('.top', null, h('.brand', null, logo(), 'DEVSKY'), ib('plus', 'Nouvelle conversation', compose)), h('.seg', { role: 'tablist' }, ui.seg), ui.net, ui.finder, ui.status, ui.filters, ui.list, ui.self), ui.main);
  $app.replaceChildren(ui.shell); if (matchMedia('(min-width:761px)').matches && !S.open) S.open = recent()[0]?.id || 0; ui.key = null;
};
addEventListener('keydown', e => { if (!ui) return; if (e.altKey && (e.key === 'ArrowUp' || e.key === 'ArrowDown') && S.tab === 'chat') { const l = recent().filter(c => !c.archived), i = l.findIndex(c => c.id === S.open), n = l[i + (e.key === 'ArrowUp' ? -1 : 1)]; if (n) { e.preventDefault(); go(n.id); } return; }
  if ((e.ctrlKey || e.metaKey) && e.key === 'k') { e.preventDefault(); tab('chat'); ui.shell.classList.remove('open'); ui.find.focus(); } if (e.key === 'Escape' && !document.querySelector('dialog[open]')) { if (S.reply || S.edit) { cancelCtx(); } else if (ui.shell.classList.contains('open')) closePane(); } });
const tab = k => { keep(); S.tab = k; const big = matchMedia('(min-width:761px)').matches; if (k === 'code' && !S.page) S.page = big ? 'apps' : ''; if (k === 'set') S.sect = big ? S.sect || 'me' : ''; ui.shell.classList.remove('open'); draw(); };
const go = id => { keep(); const c = S.convs.get(id); if (S.open !== id) S.mark = c?.unread ? { conv: id, after: c.members.find(m => m.id === S.me)?.read || 0, n: c.unread } : null; S.tab = 'chat'; S.open = id; S.reply = S.edit = null; ui.shell.classList.add('open'); history.pushState({ pane: 1 }, ''); draw(true); if (ui.sep?.isConnected && S.mark?.n > 3) ui.sep.scrollIntoView({ block: 'start' }); if (matchMedia('(hover:hover)').matches) ui.text?.focus(); };
const page = p => { S.page = p; ui.shell.classList.add('open'); history.pushState({ pane: 1 }, ''); draw(); };
const section = k => { S.sect = k; sect = null; ui.shell.classList.add('open'); history.pushState({ pane: 1 }, ''); draw(); };
const closePane = () => { keep(); ui.shell.classList.remove('open'); if (matchMedia('(max-width:760px)').matches) { S.open = 0; if (S.tab === 'code') S.page = ''; if (S.tab === 'set') S.sect = ''; } draw(); };
addEventListener('popstate', () => { if (ui && ui.shell.classList.contains('open')) closePane(); });
const keep = () => { if (S.open && ui?.text && !S.edit) S.drafts.set(S.open, ui.text.value); };
const recent = () => [...S.convs.values()].sort((a, b) => (b.pinned ? 1 : 0) - (a.pinned ? 1 : 0) || last(b) - last(a));
const last = c => { let t = c.id; for (const m of list(c.id).values()) if (m.id > t) t = m.id; return t; };

const draw = bottom => { if (!ui) return; ui.net.hidden = link.up; if (ui.cut) ui.cut.hidden = link.up; drawSide(); drawMain(bottom); const n = unread(); document.title = (n ? `(${n}) ` : '') + 'DEVSKY'; if (host() && ui.told !== n) { ui.told = n; host().postMessage({ t: 'unread', n }); } };
const unread = () => [...S.convs.values()].reduce((n, c) => n + (c.muted ? 0 : c.unread || 0), 0);
const gist = m => preview(m, true);
const preview = (m, bare) => {
  m = unseal(m); if (m.del) return 'Message supprimé'; const who = m.from === S.me ? 'Toi : ' : S.convs.get(m.conv)?.group && m.from ? user(m.from).name + ' : ' : '';
  return (bare ? '' : who) + (m.kind === 'file' ? m.meta?.voice ? 'Message vocal, ' + clock(m.meta.ms) : /^image\//.test(m.file?.mime) ? 'Photo' + (m.text ? ' : ' + m.text : '') : m.file?.name : m.kind === 'code' ? 'Extrait de code' : m.kind === 'share' ? 'Application partagée : ' + m.text : m.kind === 'call' ? 'Appel' : m.kind === 'feedback' ? 'Retour : ' + m.text : m.kind === 'poll' ? 'Sondage : ' + m.text : plain(m.text || ''));
};
// Conversations secrètes : le texte arrive chiffré. On le déchiffre une fois, sur
// l'appareil, et la vue garde la version lisible tant que le message ne change pas.
const clear = new Map();
const unseal = m => {
  const c = S.convs.get(m.conv); if (!c?.secret || m.del || !m.text?.startsWith('e1.')) return m;
  const got = clear.get(m.id); if (got?.rev === m.rev && !got.busy) return got.v;
  if (!got?.busy) {
    clear.set(m.id, { rev: m.rev, busy: true, v: got?.v || { ...m, kind: 'text', text: '🔒 …', wait: 1 } });
    sec().then(x => x.open(c, S.me, m.text)).then(e => ({ ...m, kind: e.k === 'code' ? 'code' : m.kind === 'file' ? 'file' : 'text', text: e.t || '', meta: { lang: e.l, voice: e.v, ms: e.ms, w: e.w, h: e.h }, file: m.file && { ...m.file, name: e.n || 'fichier', mime: e.m || 'application/octet-stream', size: e.s || m.file.size, sec: e.x } }),
      () => ({ ...m, kind: 'text', text: '🔒 Illisible sur cet appareil : la clé de cette conversation n’y est pas.', locked: 1 })).then(v => { clear.set(m.id, { rev: m.rev, v }); draw(); });
  }
  return clear.get(m.id).v;
};
// État d'une conversation secrète vu de cet appareil.
const secretState = c => { const mine = c.members.find(m => m.id === S.me), o = c.members.find(m => m.id !== S.me); return !mine?.key ? 'invite' : mine.dev !== S.device ? 'elsewhere' : !o?.key ? 'wait' : 'ok'; };
const secretWith = async u => { let pub; try { pub = await (await sec()).newKey(); } catch { return toast('Ce navigateur ne permet pas le chiffrement de bout en bout ici.'); } const r = await run('secret', { user: u.id, key: pub }); if (r.conv) wait(r.conv); };
const furl = m => m.file.sec ? blobUrl(m.file, m.file.mime, async b => (await sec()).openFile(S.convs.get(m.conv), S.me, b, m.file.sec, m.file.mime)) : blobUrl(m.file, m.file.mime);
const row = (c, m) => {
  const l = m || sorted(c.id).at(-1), t = S.typing.get(c.id), on = !c.group && S.online.has(other(c).id), q = S.queue.some(x => x.conv === c.id), dr = S.drafts.get(c.id);
  return h('button.row', { type: 'button', 'aria-current': S.open === c.id && !m ? 'true' : null, onclick: () => { go(c.id); if (m) jump(m.id); }, oncontextmenu: e => { if (m) return; e.preventDefault(); later('place', c)(); } }, avc(c, '', on),
    h('.b', null, h('.n', null, c.secret && h('span.lk', { title: 'Conversation secrète' }, icon('lock')), h('b', null, title(c)), l && h('time', null, day(l.at, true))), h('.p', null, h('span', null, !m && t?.size ? 'écrit…' : !m && dr && S.open !== c.id ? 'Brouillon : ' + dr : l ? preview(l) : c.secret ? 'Conversation secrète' : 'Dis bonjour'), q && icon('clock'), !m && S.calls.has(c.id) && icon('phone'), !m && c.ttl > 0 && icon('timer'), !m && c.muted && icon('quiet'), !m && c.pinned && !c.unread && h('span.pn', { title: 'Épinglée' }, icon('pin')), !m && c.unread > 0 && h('span.pill', { class: c.muted ? 'mut' : '', 'aria-label': plural(c.unread, 'message non lu', 'messages non lus') }, c.unread > 99 ? '99+' : c.unread))));
};
const drawSide = () => {
  if (!ui) return; const code = S.tab === 'code', set = S.tab === 'set', wants = S.shares.reduce((n, s) => n + s.wanted.filter(w => !w.data).length, 0);
  ui.seg.forEach((b, i) => { b.setAttribute('aria-selected', !set && (i === 1) === code); const n = i ? wants : unread(), p = b.lastChild; p.hidden = !n || (!set && (i === 1) === code); p.textContent = n > 99 ? '99+' : n; });
  ui.finder.hidden = ui.filters.hidden = code || set; ui.status.hidden = code || set || !!S.find.trim(); if (!ui.status.hidden) drawStatus(); const u = me(); ui.self.hidden = set; ui.self.replaceChildren(avu(u, 's', link.up && !S.hidden), h('.b', null, h('b.ell', null, u.name), h('small', null, 'Paramètres')), icon('gear'));
  const at = ui.list.scrollTop;
  if (set) ui.list.replaceChildren(h('button.row.idc', { type: 'button', 'aria-label': 'Modifier mon profil', onclick: () => section('me') }, avu(u, 'l'), h('b', null, u.name), h('small', null, u.about || 'Ajoute une photo et une présentation')), ...SECTIONS.slice(1).map(([k, ic, t, s]) => h('button.row', { type: 'button', 'aria-current': S.sect === k ? 'true' : null, onclick: () => section(k) }, h('.fi', null, icon(ic)), h('.b', null, h('.n', null, h('b', null, t)), h('.p', null, h('span', null, s))))));
  else if (code) ui.list.replaceChildren(...PAGES.map(([k, ic, t, s]) => h('button.row', { type: 'button', 'aria-current': S.page === k ? 'true' : null, onclick: () => page(k) }, h('.fi', null, icon(ic)), h('.b', null, h('.n', null, h('b', null, t)), h('.p', null, h('span', null, s()))))));
  else {
    const arch = [...S.convs.values()].filter(c => c.archived).length, back = c => !c.archived || (c.unread > 0 && !c.muted); if (S.filter === 'arch' && !arch) S.filter = 'all';
    ui.filters.replaceChildren(...[['all', 'Tout'], ['new', 'Non lus'], ['group', 'Groupes'], ['secret', 'Secrètes'], ['arch', 'Archives ' + arch]].filter(([k]) => (k !== 'arch' || arch) && (k !== 'secret' || [...S.convs.values()].some(c => c.secret))).map(([k, t]) => h('button', { type: 'button', 'aria-pressed': S.filter === k ? 'true' : 'false', onclick: () => { S.filter = k; drawSide(); } }, t)));
    const f = S.find.trim().toLowerCase(); let cs = recent().filter(c => f ? title(c).toLowerCase().includes(f) : S.filter === 'arch' ? c.archived : !back(c) ? false : S.filter === 'new' ? c.unread : S.filter === 'group' ? c.group : S.filter === 'secret' ? c.secret : true);
    const hits = f && S.hits?.length ? [h('p.day', null, 'Messages'), ...S.hits.filter(m => S.convs.has(m.conv)).map(m => row(S.convs.get(m.conv), m))] : [];
    ui.list.replaceChildren(...cs.map(c => row(c)), ...hits, ...(!cs.length && !hits.length ? [h('.empty', null, f ? 'Rien trouvé.' : S.filter === 'all' ? ['Personne pour l’instant.', me()?.owner && btn('Inviter quelqu’un', invite, '', 'plus')] : 'Rien ici.')] : []));
  }
  ui.list.scrollTop = at;
};
let findT; const find = () => { clearTimeout(findT); S.hits = null; drawSide(); if (S.find.trim().length > 1) findT = setTimeout(async () => { const r = await link.ask('search', { conv: 0, q: S.find }); if (r.msgs) { S.hits = r.msgs; drawSide(); } }, 250); };

// ---- conversation -----------------------------------------------------------------
const drawMain = bottom => {
  if (S.tab === 'set') { ui.key = null; return drawSet(); }
  sect = null;
  if (S.tab === 'code') { ui.key = null; return drawCode(); }
  const c = S.convs.get(S.open);
  if (!c) { ui.key = null; ui.text = null; ui.main.replaceChildren(h('.empty', null, h('h2', null, S.convs.size ? 'Choisis une conversation' : 'Ton groupe est prêt'), h('p', null, S.convs.size ? 'Ou commence-en une nouvelle.' : 'Invite une première personne : elle scanne un code QR, choisit son prénom, et vous discutez.'), me()?.owner && btn('Inviter quelqu’un', invite, '', 'plus'))); return; }
  if (ui.key !== c.id) frame(c);
  const o = other(c), live = S.calls.get(c.id), on = c.members.filter(m => S.online.has(m.id)).length;
  ui.face.replaceChildren(avc(c)); ui.name.replaceChildren(c.secret ? icon('lock') : '', title(c)); ui.sub.textContent = (c.group ? `${plural(c.members.length, 'membre', 'membres')}, ${on} en ligne` : o.gone ? 'N’est plus dans le groupe' : S.online.has(o.id) ? 'En ligne' : 'Hors ligne') + (c.ttl ? ' · éphémères' : '') + (c.secret ? ' · chiffrée de bout en bout' : '');
  drawPin(c); drawGate(c);
  ui.joinBar.hidden = !live || call?.conv === c.id; if (live) ui.joinBar.firstChild.nextSibling.textContent = 'Appel en cours : ' + live.peers.map(p => user(p.user).name).join(', ');
  const stick = bottom || ui.thread.scrollHeight - ui.thread.scrollTop - ui.thread.clientHeight < 80, all = sorted(c.id), out = [], seen = new Map(ui.nodes);
  if (!S.full.has(c.id) && all.length >= 25) out.push(ui.older);
  let prev = null, sep = S.mark?.conv === c.id; const names = new Set(c.members.map(m => firstName(user(m.id)))), readers = c.members.filter(m => m.id !== S.me), pins = new Set(c.pins);
  for (const m of all) {
    if (!prev || !sameDay(prev.at, m.at)) { out.push(h('p.day', null, day(m.at))); prev = null; }
    if (sep && m.id > S.mark.after && m.from !== S.me && m.kind !== 'info') { sep = false; out.push(ui.sep); prev = null; }
    const first = !prev || prev.from !== m.from || m.at - prev.at > 3e5 || prev.kind === 'call', seenBy = m.from === S.me ? readers.length && readers.every(r => r.read >= m.id) : false;
    const key = `${m.rev}|${first}|${seenBy}|${S.shown.has(m.id)}|${economy()}|${m.reply ? list(c.id).get(m.reply)?.rev : ''}|${m.kind === 'share' ? S.shares.length : ''}|${pins.has(m.id)}|${S.saved.has(m.id)}|${c.secret ? clear.get(m.id)?.busy + '' + clear.get(m.reply)?.busy : ''}`;
    let n = ui.nodes.get(m.id); if (!n || n.key !== key) { const el = bubble(c, m, first, seenBy, names); if (!n && ui.ready) el.classList.add('new'); n = { el, key }; ui.nodes.set(m.id, n); } seen.delete(m.id); out.push(n.el); prev = m;
  }
  for (const id of seen.keys()) ui.nodes.delete(id);
  for (const q of S.queue.filter(q => q.conv === c.id)) out.push(h('.m.me.first', null, h('.bub', null, q.sealed ? h('p', null, '🔒 Message chiffré, en attente') : q.kind === 'code' ? codeBox(q) : q.kind === 'poll' ? h('p', null, '📊 ' + q.text) : h('p', null, q.text), h('.meta', null, hour(q.at), icon('clock'), h('span.sr', null, 'en attente'))), q.err && h('button.fail', { type: 'button', onclick: () => { S.queue = S.queue.filter(x => x !== q); saveQueue(); if (ui.text && !ui.text.value && !q.sealed && q.kind !== 'poll') { ui.text.value = q.text; grow(); } draw(); } }, q.err + (q.sealed || q.kind === 'poll' ? ' Toucher pour l’effacer.' : ' Toucher pour reprendre le texte.'))));
  if (!all.length && !S.queue.length) out.push(h('.empty', null, h('h2', null, c.secret ? 'Conversation secrète' : c.group ? 'Le groupe est créé' : 'Dis bonjour à ' + title(c)), h('p', null, c.secret ? 'Chiffrée de bout en bout entre cet appareil et celui de ' + title(c) + '. L’ordinateur qui héberge ne peut pas la lire. Elle ne s’ouvre sur aucun autre appareil.' : 'Les messages restent chiffrés sur l’ordinateur qui héberge ce groupe.')));
  // Ne toucher qu'aux nœuds qui changent : la lecture d'un vocal ou une sélection de texte survit.
  let at = ui.thread.firstChild; for (const n of out) { if (n === at) at = at.nextSibling; else ui.thread.insertBefore(n, at); } while (at) { const n = at.nextSibling; at.remove(); at = n; }
  ui.ready = true; ui.ups.replaceChildren(...S.ups.filter(u => u.conv === c.id).map(u => u.el));
  if (stick) ui.thread.scrollTop = ui.thread.scrollHeight; drawTyping(); markRead();
};
// Bandeau des messages épinglés : toucher montre le suivant, comme sur Telegram.
const drawPin = c => {
  const p = c.pins || []; ui.pin.hidden = !p.length; if (!p.length) return; if (ui.pinAt == null || ui.pinAt >= p.length) ui.pinAt = p.length - 1;
  const id = p[ui.pinAt], m = list(c.id).get(id); ui.pin.firstChild.replaceChildren(icon('pin'), h('span', null, h('b', null, 'Message épinglé' + (p.length > 1 ? ` ${ui.pinAt + 1}/${p.length}` : '')), h('span.ell', null, m ? gist(m) : 'Toucher pour le retrouver')));
};
const drawGate = c => {
  const mine = c.members.find(m => m.id === S.me), st = c.secret ? secretState(c) : c.locked && !mine?.admin ? 'locked' : 'ok', o = other(c);
  ui.gate.hidden = st === 'ok'; ui.compose.hidden = st !== 'ok'; if (st === 'ok' || ui.gate.dataset.k === st + c.id) return; ui.gate.dataset.k = st + c.id;
  ui.gate.replaceChildren(icon(st === 'locked' ? 'flag' : 'lock'), h('p', null, st === 'locked' ? 'Groupe d’annonces : seuls les administrateurs écrivent. Tu peux réagir et répondre en privé.' : st === 'wait' ? `En attente : ${o.name} doit ouvrir la conversation secrète sur son appareil.` : st === 'elsewhere' ? 'Cette conversation secrète est liée à un autre de tes appareils. Ses messages ne s’ouvrent que là-bas.' : `${o.name} te propose une conversation secrète, chiffrée de bout en bout. Elle sera liée à cet appareil seulement.`),
    st === 'invite' && btn('Ouvrir ici', async () => { let pub; try { pub = await (await sec()).newKey(); } catch { return toast('Ce navigateur ne permet pas le chiffrement de bout en bout ici.'); } run('secret.accept', { conv: c.id, key: pub }); }, '', 'lock'));
};
const drawTyping = () => { if (!ui?.typing) return; const w = [...(S.typing.get(S.open)?.keys() || [])].map(i => user(i).name); ui.typing.textContent = w.length ? w.join(', ') + (w.length > 1 ? ' écrivent…' : ' écrit…') : ''; };
const markRead = () => { const c = S.convs.get(S.open); if (!c || S.tab !== 'chat' || document.hidden || !c.unread || !link.up) return; const id = sorted(c.id).at(-1)?.id; if (id && ui.sent !== id) { ui.sent = id; link.ask('read', { conv: c.id, upto: id }); } };

const frame = c => {
  ui.key = c.id; ui.nodes = new Map(); ui.ready = false;
  ui.name = h('b.ell'); ui.sub = h('small'); ui.thread = h('.thread', { role: 'log', 'aria-label': 'Messages', tabIndex: 0, onscroll: () => { ui.down.hidden = ui.thread.scrollHeight - ui.thread.scrollTop - ui.thread.clientHeight < 300; } });
  ui.typing = h('.typing', { 'aria-live': 'polite' }); ui.ctx = h('.ctx', { hidden: true }); ui.ups = h('.ups'); ui.down = ib('down', 'Aller au dernier message', () => ui.thread.scrollTo({ top: ui.thread.scrollHeight, behavior: 'smooth' }), { class: 'down', hidden: true });
  ui.older = h('button.btn.q', { type: 'button', onclick: older }, 'Messages plus anciens'); ui.older.style.alignSelf = 'center';
  ui.joinBar = h('.net', { hidden: true }, icon('phone'), h('span.ell'), btn('Rejoindre', () => dial(c.id, false))); ui.joinBar.children[1].style.flex = '1';
  ui.pinAt = null; ui.pin = h('.pinbar', { hidden: true }, h('button', { type: 'button', onclick: () => { const p = S.convs.get(c.id)?.pins || []; if (!p.length) return; jump(p[ui.pinAt]); ui.pinAt = (ui.pinAt + p.length - 1) % p.length; drawPin(S.convs.get(c.id)); } }), ib('more', 'Tous les messages épinglés', () => later('pins', S.convs.get(c.id))()));
  ui.gate = h('.gatebox', { hidden: true }); ui.sep = h('p.sep', { role: 'separator' }, 'Nouveaux messages');
  ui.text = h('textarea', { rows: 1, placeholder: 'Écrire un message', 'aria-label': 'Écrire un message', maxLength: 8000, enterkeyhint: 'enter', oninput: () => { grow(); drawBar(); hint(); }, onkeydown: key, onpaste: e => { const f = [...e.clipboardData.files]; if (f.length) { e.preventDefault(); attach(f); } } });
  ui.pick = h('input', { type: 'file', multiple: true, hidden: true, onchange: () => { attach([...ui.pick.files]); ui.pick.value = ''; } });
  ui.bar = h('.bar'); ui.goB = ib('send', 'Envoyer', send, { class: 'go' }); ui.micB = ib('mic', 'Enregistrer un message vocal', record);
  ui.cut = h('.net.phone', { role: 'status', hidden: link.up }, icon('net'), 'Pas de connexion. Tes messages partiront au retour.');
  const o = other(c);
  ui.main.replaceChildren(h('header.head', null, ib('back', 'Retour', closePane, { class: 'back' }), ui.face = h('div'), h('button.t', { type: 'button', onclick: () => details(c.id), 'aria-label': 'Détails de ' + title(c) }, ui.name, ui.sub), !o?.gone && [ib('phone', 'Appel vocal', () => dial(c.id, false)), ib('video', 'Appel vidéo', () => dial(c.id, true), { class: 'wide' }), S.owner && !c.secret && ib('screen', 'Partager une application', () => shareTo(c.id), { class: 'wide' })], ib('more', 'Plus', () => details(c.id))), ui.cut, ui.joinBar, ui.pin, ui.thread, ui.down, ui.typing,
    ui.gate, ui.compose = h('.compose', null, ui.ctx, ui.ups, ui.pick, ui.bar)); ui.text.value = S.drafts.get(c.id) || ''; drawBar(true); requestAnimationFrame(grow);
  ui.main.ondragover = e => e.preventDefault(); ui.main.ondrop = e => { e.preventDefault(); if (e.dataTransfer.files.length && S.tab === 'chat') attach([...e.dataTransfer.files]); };
};
const drawBar = force => { const full = !!ui.text.value.trim() || !!S.edit; if (!force && ui.full === full) return; ui.full = full; const f = document.activeElement === ui.text; ui.bar.replaceChildren(ib('clip', 'Joindre', () => attachMenu()), ui.text, full ? ui.goB : ui.micB); if (f) ui.text.focus(); };
const grow = () => { ui.text.style.height = '44px'; ui.text.style.height = Math.min(168, ui.text.scrollHeight) + 'px'; ui.text.style.overflowY = ui.text.scrollHeight > 168 ? 'auto' : 'hidden'; };
let hintAt = 0; const hint = () => { if (Date.now() - hintAt > 3000 && ui.text.value) { hintAt = Date.now(); link.ask('typing', { conv: S.open }); } };
const wrap = mark => { const t = ui.text, a = t.selectionStart, b = t.selectionEnd; t.setRangeText(mark + t.value.slice(a, b) + mark, a, b, a === b ? 'end' : 'select'); if (a === b) t.selectionStart = t.selectionEnd = a + mark.length; grow(); drawBar(); };
const key = e => { const fmt = (e.ctrlKey || e.metaKey) && { b: '**', i: '__', e: '`' }[e.key.toLowerCase()] || (e.ctrlKey || e.metaKey) && e.shiftKey && { x: '~~', p: '||' }[e.key.toLowerCase()]; if (fmt) { e.preventDefault(); return wrap(fmt); }
  if (e.key === 'Enter' && !e.shiftKey && !e.isComposing && matchMedia('(hover:hover)').matches) { e.preventDefault(); send(); } if (e.key === 'ArrowUp' && !ui.text.value) { const m = sorted(S.open).filter(m => m.from === S.me && !m.del && (m.kind === 'text' || m.kind === 'code')).at(-1); if (m) { e.preventDefault(); editMsg(m); } } };
const send = async () => {
  const text = ui.text.value, c = S.open, conv = S.convs.get(c); if (!text.trim()) return;
  if (S.edit) { const m = S.edit; cancelCtx(); const f = m.file, x = m.meta || {}; await run('edit', { msg: m.id, text: conv?.secret ? await (await sec()).seal(conv, S.me, f ? { k: 'file', t: text, n: f.name, m: f.mime, s: f.size, x: f.sec, v: x.voice, ms: x.ms, w: x.w, h: x.h } : { k: m.kind, t: text, l: x.lang }) : text }); return; }
  const fence = /^```(\w*)\n?([\s\S]*?)\n?```$/.exec(text.trim());
  let m = { conv: c, kind: fence ? 'code' : 'text', text: fence ? fence[2] : text.trim() }; if (fence?.[1]) m.meta = { lang: fence[1] }; if (S.reply) m.reply = S.reply.id;
  // Secret : chiffré AVANT la file d'attente. Le texte lisible n'est jamais écrit sur l'appareil.
  if (conv?.secret) { try { m = { conv: c, kind: 'text', sealed: 1, reply: m.reply, text: await (await sec()).seal(conv, S.me, { k: m.kind, t: m.text, l: m.meta?.lang }) }; } catch { return toast('Chiffrement impossible : la clé de cette conversation manque sur cet appareil.'); } }
  ui.text.value = ''; S.drafts.delete(c); cancelCtx(); grow(); enqueue(m); hintAt = 0;
};
const shareTo = id => { S.target = id; S.tab = 'code'; page('apps'); };
const cancelCtx = () => { if (S.edit) ui.text.value = S.drafts.get(S.open) || ''; S.reply = S.edit = null; ui.ctx.hidden = true; drawBar(true); grow(); };
const context = (label, m) => { ui.ctx.replaceChildren(h('div', null, h('b', null, label), h('.ell', null, gist(m))), ib('x', 'Annuler', cancelCtx)); ui.ctx.hidden = false; ui.text.focus(); };
const replyTo = m => { if (S.edit) cancelCtx(); S.reply = m; context('Répondre à ' + (m.from === S.me ? 'toi-même' : user(m.from).name), m); };
const editMsg = m => { keep(); S.reply = null; S.edit = m; ui.text.value = m.text || ''; context('Modifier le message', m); drawBar(true); grow(); };
const older = async () => { const c = S.open, first = sorted(c)[0]?.id || 0; ui.older.disabled = true; const r = await link.ask('history', { conv: c, before: first }); ui.older.disabled = false; if (r.err) return toast(r.err); r.msgs.forEach(m => list(c).set(m.id, m)); if (r.msgs.length < 50) S.full.add(c); const b = ui.thread.scrollHeight - ui.thread.scrollTop; draw(); ui.thread.scrollTop = ui.thread.scrollHeight - b; };
const jump = async id => { for (let i = 0; i < 20 && !list(S.open).has(id) && !S.full.has(S.open); i++) await older(); const n = ui.nodes.get(id)?.el; if (!n) return; n.scrollIntoView({ block: 'center' }); n.classList.remove('flash'); void n.offsetWidth; n.classList.add('flash'); };

const codeBox = m => h('.code', null, h('header', null, m.meta?.lang || 'code', ib('copy', 'Copier le code', () => copy(m.text))), h('pre', { tabIndex: 0 }, paint(m.text)));
const media = m => {
  const f = m.file, img = /^image\/(png|jpeg|webp|gif)$/.test(f.mime);
  if (m.meta?.voice) return voice(m);
  if (img) {
    const auto = !economy() || cached(f.id) || S.shown.has(m.id) || m.from === S.me, box = h('button.pic', { type: 'button', 'aria-label': 'Voir la photo' });
    if (!auto) { box.classList.add('wait'); box.append(icon('image'), 'Voir la photo', h('small', null, size(f.size))); box.onclick = () => { S.shown.add(m.id); draw(); }; return box; }
    const i = h('img', { alt: m.text || 'Photo de ' + user(m.from).name, width: m.meta?.w || 360, height: m.meta?.h || 240 }); box.append(i); if (m.meta?.w) box.style.width = Math.min(360, m.meta.w) + 'px';
    furl(m).then(u => i.src = u, () => { box.replaceChildren('Photo indisponible'); box.classList.add('wait'); });
    box.onclick = () => { const d = h('dialog.view', { 'aria-label': 'Photo' }, h('header', null, ib('down', 'Télécharger', () => save(f, m)), ib('x', 'Fermer', () => d.close())), h('img', { alt: i.alt, src: i.src })); d.addEventListener('close', () => d.remove()); document.body.append(d); d.showModal(); }; return box;
  }
  return h('button.file', { type: 'button', onclick: () => save(f, m) }, h('span.fi', null, icon(f.sec ? 'lock' : 'file')), h('span', null, h('b', null, f.name), h('small', null, size(f.size) + ', télécharger')));
};
const save = async (f, m) => {
  if (f.sec) { try { return h('a', { href: await furl(m), download: f.name }).click(); } catch { return toast('Ce fichier secret est illisible sur cet appareil.'); } }
  const r = await link.ask('file.link', { file: f.id }); if (r.err) return toast(r.err); bytes.down += f.size; h('a', { href: r.url, download: f.name }).click();
};
let playing = null;
const voice = m => {
  const bar = h('progress', { max: 1, value: 0, 'aria-label': 'Lecture' }), t = h('small', null, clock(m.meta.ms || 0)); let a = null;
  const b = ib('play', 'Écouter', async () => {
    if (!a) { b.disabled = true; try { a = new Audio(await furl(m)); } catch { toast('Message vocal indisponible.'); return; } finally { b.disabled = false; } a.ontimeupdate = () => { const d = (m.meta.ms || 1) / 1000; bar.value = Math.min(1, a.currentTime / d); t.textContent = clock((d - a.currentTime) * 1000); }; a.onended = () => { bar.value = 0; t.textContent = clock(m.meta.ms || 0); }; a.onplay = a.onpause = () => { b.replaceChildren(icon(a.paused ? 'play' : 'pause')); b.ariaLabel = a.paused ? 'Écouter' : 'Mettre en pause'; }; }
    if (a.paused) { playing?.pause(); playing = a; a.play().catch(() => toast('Ce format audio n’est pas lisible ici.')); } else a.pause();
  }); return h('.voice', null, b, bar, t);
};
const shareCard = m => {
  const on = m.meta?.on, mine = S.shares.find(s => s.id === m.id);
  return h('.card', null, h('.h', null, h('.fi', null, icon('code')), h('div', null, h('b', null, m.text), h('div', { class: on ? 'live' : 'tag' }, on ? 'En direct maintenant' : 'Partage terminé'))), on && h('.acts', null, btn('Essayer', () => openShare(m), '', 'open'), mine && btn('Arrêter', () => run('share.stop', { share: m.id }, 'Partage arrêté'), 'q')));
};
const openShare = async m => { const w = window.open('about:blank', '_blank'); if (w) w.opener = null; const r = await link.ask('share.open', { share: m.id }); if (r.err) { w?.close(); return toast(r.err); } if (w) w.location.href = r.url; else location.href = r.url; };
const pollBox = m => {
  const o = m.meta?.opts || [], votes = m.votes || {}, total = new Set(Object.values(votes).flat()).size, picked = o.map((_, i) => !!votes[i]?.includes(S.me)), closed = !!m.meta?.closed, show = closed || picked.some(Boolean);
  return h('.poll', null, h('b', null, m.text), h('small', null, (closed ? 'Sondage clos' : m.meta?.multi ? 'Plusieurs réponses possibles' : 'Une seule réponse') + ' · ' + plural(total, 'votant', 'votants')),
    o.map((t, i) => { const n = votes[i]?.length || 0, pct = total ? Math.round(n * 100 / total) : 0, b = h('button.opt', { type: 'button', 'aria-pressed': picked[i] ? 'true' : 'false', disabled: closed, title: (votes[i] || []).map(u => user(u).name).join(', '),
      onclick: e => { e.stopPropagation(); run('vote', { msg: m.id, opts: m.meta?.multi ? o.map((_, j) => j).filter(j => j === i ? !picked[j] : picked[j]) : picked[i] ? [] : [i] }); } }, picked[i] && icon('check'), h('span.l', null, t), show && h('span.v', null, pct + ' %')); if (show) b.style.setProperty('--p', pct + '%'); return b; }),
    m.from === S.me && !closed && h('button.lnk', { type: 'button', onclick: e => { e.stopPropagation(); run('poll.close', { msg: m.id }, 'Sondage clos'); } }, 'Clore le sondage'));
};
const bubble = (c, m, first, seen, names) => {
  if (m.kind === 'info') return h('p.info', null, m.text);
  if (m.kind === 'call' && !m.del) return h('p.info', null, m.meta?.on ? `${user(m.from).name} a lancé un appel à ${hour(m.at)}` : `Appel de ${user(m.from).name}, ${m.meta?.ms ? clock(m.meta.ms) : 'interrompu'}`);
  m = unseal(m); const mine = m.from === S.me, u = user(m.from), q = m.reply && list(c.id).get(m.reply), self = firstName(me()), pinned = c.pins?.includes(m.id);
  const b = h('.bub', { onclick: e => { if (matchMedia('(hover:none)').matches && !e.target.closest('a,button,pre')) actions(m); }, oncontextmenu: e => { if (e.target.closest('a') || String(getSelection())) return; e.preventDefault(); actions(m); }, ondblclick: () => !m.del && replyTo(m) },
    c.group && !mine && first && h('span.who', { class: 'n' + u.color }, u.name), !m.del && m.meta?.fwd && h('span.fwd', null, icon('fwd'), 'Transféré de ' + user(m.meta.fwd).name),
    m.reply && !m.del && h('button.quote', { type: 'button', onclick: () => jump(m.reply) }, h('b', null, q ? user(q.from).name : 'Message'), h('span', null, q ? gist(q) : 'Voir le message cité')),
    m.meta?.status && !m.del && h('.quote', null, h('b', null, mine ? 'Réponse à son statut' : 'Réponse à ton statut'), h('span', null, m.meta.status)),
    m.del ? h('p.gone', null, 'Message supprimé') : m.kind === 'file' ? [media(m), m.text && h('p', null, rich(m.text, names, self))] : m.kind === 'code' ? codeBox(m) : m.kind === 'share' ? shareCard(m) : m.kind === 'poll' ? pollBox(m) : m.kind === 'feedback' ? [h('span.tag', null, icon('flag'), 'Retour' + (m.meta?.app ? ' sur ' + m.meta.app : '')), h('p', null, m.text), m.meta?.page && h('small.gone', null, m.meta.page + (m.meta.screen ? ', écran ' + m.meta.screen : ''))] : h('p', { class: m.wait || m.locked ? 'gone' : '' }, rich(m.text, names, self)),
    h('.meta', null, pinned && h('span', { title: 'Épinglé' }, icon('pin')), S.saved.has(m.id) && h('span', { title: 'Enregistré' }, icon('star')), m.ttl > 0 && h('span', { title: 'Message éphémère' }, icon('timer')), m.edited && 'modifié', hour(m.at), mine && !m.del && [icon(seen ? 'read' : 'check'), h('span.sr', null, seen ? 'lu' : 'envoyé')], !m.del && h('button', { type: 'button', class: 'act', 'aria-label': 'Actions sur ce message', onclick: () => actions(m) }, icon('more'))));
  return h('.m', { class: (mine ? 'me' : '') + (first ? ' first' : '') }, !mine && (first ? avu(u, 's') : h('span')), b,
    m.react && h('.re', null, Object.entries(m.react).map(([e, who]) => h('button', { type: 'button', 'aria-pressed': who.includes(S.me) ? 'true' : 'false', title: who.map(i => user(i).name).join(', '), 'aria-label': `${e}, ${who.map(i => user(i).name).join(', ')}`, onclick: () => run('react', { msg: m.id, emoji: e, on: !who.includes(S.me) }) }, e + ' ' + who.length))));
};
// ---- pièces jointes ------------------------------------------------------------------
const attachMenu = () => { const d = dialog('Joindre', h('.menu', null, [['image', 'Photo', () => { ui.pick.accept = 'image/*'; ui.pick.click(); }], ['file', 'Fichier', () => { ui.pick.accept = ''; ui.pick.click(); }], ['code', 'Extrait de code', codeForm], !S.convs.get(S.open)?.secret && ['poll', 'Sondage', later('poll', S.open)]].filter(Boolean).map(([i, t, f]) => h('button', { type: 'button', onclick: () => { d.close(); f(); } }, icon(i), t)))); };
const codeForm = () => { const lang = h('input', { type: 'text', maxLength: 24, placeholder: 'js, python, cpp…' }), t = h('textarea', { rows: 9, maxLength: 8000, spellcheck: 'false' }); t.style.fontFamily = 'ui-monospace,Consolas,monospace'; const conv = S.open, d = dialog('Extrait de code', h('label.f', null, 'Langage (facultatif)', lang), h('label.f', null, 'Code', t), btn('Envoyer', () => { if (!t.value.trim()) return t.focus(); enqueue({ conv, kind: 'code', text: t.value, meta: lang.value ? { lang: lang.value } : undefined }); d.close(); }, '', 'send')); t.focus(); };
const shrink = async (file, max, q) => { const b = await createImageBitmap(file), k = Math.min(1, max / Math.max(b.width, b.height)), c = h('canvas'); c.width = Math.round(b.width * k); c.height = Math.round(b.height * k); c.getContext('2d').drawImage(b, 0, 0, c.width, c.height); const make = t => new Promise(r => c.toBlob(r, t, q)); let out = await make('image/webp'); if (!out || out.type !== 'image/webp') out = await make('image/jpeg'); return { blob: out, w: c.width, h: c.height, full: { w: b.width, h: b.height } }; };
const attach = async files => {
  const conv = S.open;
  for (const f of files.slice(0, 20)) {
    if (!/^image\/(png|jpeg|webp|gif|avif|bmp)$/.test(f.type) || f.type === 'image/gif') { transfer(conv, f, f.name, {}); continue; }
    let small; try { small = await shrink(f, economy() ? 960 : 1600, economy() ? .5 : .72); } catch { transfer(conv, f, f.name, {}); continue; }
    const u = URL.createObjectURL(small.blob), cap = h('input', { type: 'text', maxLength: 1000, placeholder: 'Ajouter une légende' }), orig = h('input', { type: 'checkbox' }), label = () => 'Envoyer, ' + size(orig.checked ? f.size : small.blob.size), b = btn(label(), () => { const o = orig.checked || small.blob.size > f.size; transfer(conv, o ? f : small.blob, o ? f.name : f.name.replace(/\.\w+$/, '') + (small.blob.type === 'image/webp' ? '.webp' : '.jpg'), o ? small.full : { w: small.w, h: small.h }, cap.value); d.close(); }), i = h('img', { src: u, alt: 'Aperçu' });
    orig.onchange = () => b.textContent = label(); const pic = h('.pic', null, i); pic.style.maxWidth = '100%'; const d = dialog('Envoyer la photo', pic, cap, h('label.tick', null, orig, h('span', null, 'Qualité d’origine, ' + size(f.size))), b); await new Promise(r => d.addEventListener('close', r)); URL.revokeObjectURL(u);
  }
};
const transfer = async (conv, blob, name, meta, text = '') => {
  const bar = h('progress', { max: 1, value: 0, 'aria-label': 'Envoi de ' + name }), info = h('span.ell', null, name + ', ' + size(blob.size)), ctl = new AbortController(), up = { conv }, cid = uid();
  up.el = h('.up', null, info, ib('x', 'Annuler l’envoi', () => ctl.abort()), bar); S.ups.push(up); draw(true);
  try {
    const c = S.convs.get(conv);
    if (c?.secret) { // le fichier part chiffré ; son nom, son type et sa légende voyagent dans le texte chiffré.
      if (blob.size > 200e6) throw Error('Une conversation secrète accepte 200 Mo par fichier.');
      const x = await sec(), mime = (blob.type || 'application/octet-stream').split(';')[0], sealed = await x.sealFile(c, S.me, blob);
      text = await x.seal(c, S.me, { k: 'file', t: text, n: name, m: mime, s: blob.size, x: sealed.nonce, v: meta.voice, ms: meta.ms, w: meta.w, h: meta.h }); blob = sealed.blob; name = 'secret'; meta = {};
    }
    let r; for (;;) { r = await link.ask('file', { conv, name, mime: (blob.type || 'application/octet-stream').split(';')[0], size: blob.size }); if (!r.cut) break; if (ctl.signal.aborted) throw new DOMException('', 'AbortError'); await new Promise(k => setTimeout(k, 1500)); } if (r.err) throw Error(r.err);
    await upload(r.file, blob, p => bar.value = p, ctl.signal); const m = { cid, conv, kind: 'file', file: r.file, text, ...(Object.keys(meta).length && { meta }) };
    for (;;) { const a = await link.ask('post', m); if (!a.cut) { if (a.err) throw Error(a.err); break; } await new Promise(k => setTimeout(k, 1500)); }
  } catch (e) { toast(e.name === 'AbortError' ? 'Envoi annulé' : `« ${name} » n’est pas parti. ${e.message}`); } S.ups = S.ups.filter(x => x !== up); draw(true);
};
const record = async () => {
  if (!navigator.mediaDevices || !window.MediaRecorder) return toast('Ce navigateur ne permet pas d’enregistrer.'); let s; try { s = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true, noiseSuppression: true, channelCount: 1 } }); } catch { return toast('Autorise le micro dans les réglages du navigateur.'); }
  const type = ['audio/webm;codecs=opus', 'audio/ogg;codecs=opus', 'audio/mp4'].find(t => MediaRecorder.isTypeSupported(t)), r = new MediaRecorder(s, { mimeType: type, audioBitsPerSecond: economy() ? 12000 : 24000 }), parts = [], conv = S.open, t0 = Date.now(), t = h('span', null, '0:00'); let keepIt = false;
  const stop = k => { keepIt = k; clearInterval(tk); r.stop(); s.getTracks().forEach(x => x.stop()); if (S.open === conv && ui.bar) drawBar(true); }, tk = setInterval(() => { t.textContent = clock(Date.now() - t0); if (Date.now() - t0 > 9e5) stop(true); }, 300);
  r.ondataavailable = e => e.data.size && parts.push(e.data); r.onstop = () => { const ms = Date.now() - t0; if (keepIt && ms > 700) transfer(conv, new Blob(parts, { type: type.split(';')[0] }), 'vocal.' + (type.includes('mp4') ? 'm4a' : type.includes('ogg') ? 'ogg' : 'webm'), { voice: 1, ms }); else if (keepIt) toast('Trop court. Garde l’enregistrement un peu plus longtemps.'); };
  r.start(1000); ui.bar.replaceChildren(ib('bin', 'Abandonner', () => stop(false)), h('.rec', { role: 'status' }, h('i'), t, 'Enregistrement'), ib('send', 'Envoyer le message vocal', () => stop(true), { class: 'go' })); ui.full = null;
};

// ---- fenêtres ---------------------------------------------------------------------------
const people = () => [...S.users.values()].filter(u => u.id !== S.me && !u.gone).sort((a, b) => a.name.localeCompare(b.name));
const wait = (id, n = 0) => S.convs.has(id) ? go(id) : n < 40 && setTimeout(() => wait(id, n + 1), 50);
const group = () => { const t = h('input', { type: 'text', maxLength: 80, placeholder: 'Famille, Projet L3…' }), pick = people().map(u => { const c = h('input', { type: 'checkbox' }); c.user = u.id; return [c, h('label.tick', null, c, avu(u, 's'), u.name)]; }), d = dialog('Nouveau groupe', h('label.f', null, 'Nom du groupe', t), h('div', null, pick.map(p => p[1])), btn('Créer le groupe', async () => { const r = await run('group', { title: t.value, members: pick.filter(p => p[0].checked).map(p => p[0].user) }); if (r.conv) { d.close(); wait(r.conv); } })); t.focus(); };
const showCode = (head, text, r) => dialog(head, h('p.lead', null, text), qr(r.url), h('p.ticket', null, r.code), h('.acts', null, btn('Copier le lien', () => copy(r.url), '', 'copy'), navigator.share && btn('Envoyer', () => navigator.share({ url: r.url }).catch(() => {}), 'q')), h('details', null, h('summary', null, 'Le téléphone affiche un avertissement ?'), h('p.lead', null, 'C’est normal : la liaison est chiffrée, mais le certificat est créé par ton ordinateur et non par une autorité. Choisis « Paramètres avancés », puis « Continuer ». Pour vérifier, compare l’empreinte du certificat :'), h('p.ticket', null, r.print.match(/.{1,4}/g).join(' '))));
const invite = async () => { const r = await run('invite'); if (r.url) showCode('Inviter quelqu’un', 'La personne se connecte au même Wi-Fi que toi, puis scanne ce code avec l’appareil photo. Il est valable 24 heures.', r); };
const device = async () => { const r = await run('device'); if (r.url) showCode('Ajouter mon téléphone', 'Scanne ce code avec ton autre appareil. Il ouvre TON compte : ne l’envoie à personne. Valable 10 minutes, une seule fois.', r); };
const relink = async o => { const r = await run('own.link', { user: o.id }); if (r.url) showCode('Nouveau lien pour ' + o.name, `Il ouvre le compte de ${o.name}, avec ses messages. Ne l’envoie qu’à cette personne. Valable une heure, une seule fois.`, r); };
// ---- paramètres ------------------------------------------------------------------------
let sect = null; // page ouverte : gardée telle quelle pendant la synchronisation, pour ne pas effacer une saisie.
const SECTIONS = [['me', 'user', 'Profil', 'Photo, nom, présentation'], ['look', 'look', 'Apparence', 'Thème, taille du texte'], ['bell', 'bell', 'Notifications', 'Sons, aperçu, silence'], ['data', 'disk', 'Données et stockage', 'Espace, fichiers, économie'],
  ['safe', 'lock', 'Confidentialité', 'Présence, personnes bloquées'], ['dev', 'phone', 'Appareils', 'Où ton compte est ouvert'], ['adv', 'gear', 'Avancé', 'Réseau, dossiers, version']];
let parts = null; const setup = m => m.makeSettings({ S, run, link, me, user, title, convs: () => recent(), chime: () => { rang = 0; chime(); }, close: () => closePane(), face: avu, save: (f, x) => save(x ? unseal(x).file : f, x && unseal(x)), device: () => device(),
  show: m => { go(m.conv); jump(m.id); }, eco: () => call?.peers.forEach(p => call.limits(p)),
  host, logout: async () => { await link.ask('logout', { token: token() }); link.close(); setToken(null); S.queue = []; saveQueue(); location.reload(); } });
const drawSet = () => { if (!S.sect) return ui.main.replaceChildren();
  // Chargé à la première ouverture : l'arrivée sur la messagerie reste légère.
  if (!parts) { ui.main.replaceChildren(h('p.boot', { role: 'status' }, 'Ouverture…')); import('./settings.js').then(m => { parts ??= setup(m); draw(); }, () => ui.main.replaceChildren(h('.empty', null, 'Pas de connexion. Réessaie au retour du réseau.', btn('Réessayer', () => draw(), 'q')))); return; }
  if (sect?.isConnected && sect.k === S.sect) { sect.refresh?.(); return; } sect = parts[S.sect](); sect.k = S.sect; ui.main.replaceChildren(sect); };

// ---- appels --------------------------------------------------------------------------------
let ringEl = null, ringT;
const ring = e => { const inside = e.peers.some(p => p.user === S.me), first = e.peers.length === 1 && !inside, c = S.convs.get(e.conv); if (ringEl && ringEl.conv === e.conv && (inside || !e.peers.length)) { ringEl.remove(); ringEl = null; clearTimeout(ringT); } if (!first || call || ringEl || !c || S.blocked.has(e.peers[0].user) || Date.now() - e.began > 45000) return; const w = user(e.peers[0].user), end = () => { ringEl?.remove(); ringEl = null; }; ringEl = h('.ring', { role: 'alertdialog', 'aria-label': 'Appel de ' + w.name }, avu(w), h('div', null, h('b.ell', null, w.name), h('small', null, c.group ? 'appelle dans ' + c.title : 't’appelle')), ib('x', 'Ignorer', end), btn('Répondre', () => { end(); dial(e.conv, false); }, '', 'phone')); ringEl.conv = e.conv; document.body.append(ringEl); if (!c.muted && !pref('dnd', false)) { if (pref('sound')) chime(); if (document.hidden || !document.hasFocus()) alertUser(w.name, c.group ? 'appelle dans ' + c.title : 't’appelle', e.conv); } navigator.vibrate?.([300, 200, 300]); ringT = setTimeout(end, 45000); };
const dial = async (id, video) => { if (call) return toast('Tu es déjà dans un appel.'); const c = S.convs.get(id); let Call; try { ({ Call } = await import('./call.js')); } catch { return toast('Pas de connexion. Réessaie au retour du réseau.'); } if (call) return; call = new Call(link, id, title(c), u => user(u ?? S.me), () => { call = null; draw(); }); const err = await call.start(video); if (err) { call = null; toast(err); } else { const l = S.calls.get(id); if (l) call.members(l.peers.filter(p => p.peer !== S.peer)); } draw(); };

// ---- volet Code ------------------------------------------------------------------------------
const allMsgs = kind => [...S.msgs.values()].flatMap(l => [...l.values()].filter(m => m.kind === kind && !m.del)).sort((a, b) => b.id - a.id);
const PAGES = [['apps', 'code', 'Applications', () => { const n = allMsgs('share').filter(m => m.meta?.on).length; return n ? plural(n, 'partagée en direct', 'partagées en direct') : 'Faire tester sans déployer'; }], ['meet', 'video', 'Réunions', () => S.calls.size ? plural(S.calls.size, 'en cours', 'en cours') : 'Voix, caméra et écran'], ['files', 'bolt', 'Envoi direct', () => 'Gros fichiers et dossiers'], ['back', 'flag', 'Retours', () => { const n = allMsgs('feedback').length; return n ? plural(n, 'retour reçu', 'retours reçus') : 'Ce que disent les testeurs'; }]];
const shell = (head, text, ...body) => h('.page', null, h('div', null, h('.line', null, ib('back', 'Retour', closePane, { class: 'back' }), h('h1', null, head)), h('p.lead', null, text), body));
let codeKey = ''; const drawCode = () => {
  if (!S.page) { ui.main.replaceChildren(); return; } const key = S.page + JSON.stringify([S.shares, [...S.calls.values()], S.scan, S.target, S.rx, S.tx, allMsgs('feedback').length, allMsgs('share').map(m => m.rev), S.convs.size]); if (key === codeKey && ui.main.firstChild?.dataset?.p === S.page) return; codeKey = key;
  const at = ui.main.firstChild?.dataset?.p === S.page ? ui.main.firstChild.scrollTop : 0, el = ({ apps, meet, files, back })[S.page](); el.dataset.p = S.page; ui.main.replaceChildren(el); el.scrollTop = at;
};
const scan = async () => { const r = await run('share.scan'); if (r.services) { S.scan = r.services; draw(); } };
const chooser = () => { const s = h('select', { 'aria-label': 'Conversation', onchange: () => { S.target = +s.value; } }, recent().map(c => h('option', { value: String(c.id), selected: c.id === S.target }, title(c)))); if (!S.convs.has(S.target)) S.target = recent()[0]?.id; return s; };
const apps = () => {
  const live = allMsgs('share').filter(m => m.meta?.on); if (S.owner && !S.scan) { S.scan = []; scan(); }
  const mine = S.shares.map(s => h('section.box', null, h('.line', null, h('.g', null, h('h2', null, s.name), h('small', null, `Port ${s.port}, dans ${S.convs.has(s.conv) ? title(S.convs.get(s.conv)) : 'une conversation'}, ${plural(s.guests, 'testeur', 'testeurs')}`)), btn('Ouvrir', () => openShare({ id: s.id }), 'q', 'open'), btn('Arrêter', () => run('share.stop', { share: s.id }, 'Partage arrêté'), 'd')),
    s.wanted.map(w => h('.line', null, icon(w.data ? 'lock' : 'bolt'), h('.g', null, h('b', null, 'Port ' + w.port), h('small', null, w.data ? 'Demandé, mais c’est une base de données : elle reste protégée.' : 'L’application l’appelle depuis la page. Sans lui, une partie ne marchera pas.')), !w.data && btn('Autoriser', () => run('share.allow', { share: s.id, port: w.port, on: true }, 'Autorisé. Le testeur recharge la page.')))),
    s.allowed.filter(p => p !== s.port).map(p => h('.line', null, icon('check'), h('.g', null, 'Port ' + p + ' relié'), btn('Couper', () => run('share.allow', { share: s.id, port: p, on: false }), 'q')))));
  const web = (S.scan || []).filter(s => s.kind === 'web'), rest = (S.scan || []).filter(s => s.kind === 'other');
  const offer = s => { const kin = (S.scan || []).filter(x => x.group && x.group === s.group && x.port !== s.port), near = kin.filter(x => x.kind !== 'data'), data = [...new Set([s, ...kin].flatMap(x => x.uses))].map(p => S.scan.find(x => x.port === p)).filter(x => x?.kind === 'data'), name = h('input', { type: 'text', maxLength: 60, value: '', placeholder: 'Ma boutique' }), checks = near.map(x => { const c = h('input', { type: 'checkbox', checked: x.kind === 'web' && x.port < 49152 }); c.port = x.port; return [c, h('label.tick', null, c, h('span', null, `Port ${x.port}, ${x.process}`))]; });
    const d = dialog('Partager le port ' + s.port, h('label.f', null, 'Nom affiché', name), h('label.f', null, 'Avec qui', chooser()), checks.length && h('div', null, h('b', null, 'Lancés avec ce projet'), h('p.lead', null, 'Les testeurs y seront reliés sans rien configurer.'), checks.map(c => c[1])), data.length && h('p.tag', null, icon('lock'), 'Protégé, jamais partagé : ' + data.map(x => `${x.process} (${x.port})`).join(', ')), h('p.lead', null, 'Les testeurs reçoivent les pages de ton application, comme sur un site en ligne, mais jamais tes fichiers, ton serveur ni ta base. Pour cacher aussi le code des pages, partage la version de production.'), btn('Partager maintenant', async () => { const r = await run('share.start', { port: s.port, conv: S.target, name: name.value, also: checks.filter(c => c[0].checked).map(c => c[0].port) }); if (r.share) { d.close(); toast('En direct. Le lien est dans la conversation.'); } }, '', 'screen')); name.focus(); };
  const line = s => h('.line', null, h('.g', null, h('b', null, 'Port ' + s.port), h('small', null, s.process || 'programme inconnu')), btn('Partager', () => offer(s), s.kind === 'web' ? '' : 'q'));
  return shell('Applications', S.owner ? 'Fais essayer ton projet depuis ton ordinateur : les testeurs l’utilisent sans recevoir ton projet.' : 'Les applications que ton équipe te fait essayer en ce moment.', mine,
    !S.owner && (live.length ? live.map(m => h('section.box', null, shareCard(m))) : h('.box', null, h('p.lead', null, 'Rien en direct. Tu verras ici les applications dès que quelqu’un en partage une.'))),
    S.owner && h('section.box', null, h('.line', null, h('h2.g', null, 'Sur cet ordinateur'), btn('Actualiser', scan, 'q')), web.length ? web.map(line) : h('p.lead', null, 'Aucun serveur web détecté. Lance ton projet (par exemple « npm run dev »), puis actualise.'), rest.length > 0 && h('details', null, h('summary', null, plural(rest.length, 'autre programme', 'autres programmes')), rest.map(line))),
    S.owner && h('.box', null, h('.line', null, icon('lock'), h('.g', null, h('b', null, 'Partage par Internet'), h('small', null, 'Prêt mais fermé pour l’instant. Le partage marche sur le même réseau.')))));
};
const meet = () => shell('Réunions', 'Voix, caméra et écran, jusqu’à 8 appareils sur le même réseau. Tous les membres de la conversation peuvent entrer.', [...S.calls.values()].map(c => S.convs.has(c.conv) && h('section.box', null, h('.line', null, h('.g', null, h('h2', null, title(S.convs.get(c.conv))), h('small', null, c.peers.map(p => user(p.user).name).join(', '))), call?.conv === c.conv ? h('span.live', null, 'Tu y es') : btn('Rejoindre', () => dial(c.conv, false), '', 'phone')))),
  h('section.box', null, h('h2', null, 'Démarrer'), S.convs.size ? [h('label.f', null, 'Avec', chooser()), h('.acts', null, btn('Lancer la réunion', () => dial(S.target, false), '', 'mic'), btn('Avec caméra', () => dial(S.target, true), 'q', 'video'))] : h('p.lead', null, 'Invite d’abord quelqu’un.')));
const back = () => { const l = allMsgs('feedback'); return shell('Retours', 'Pendant un essai, le bouton « Signaler » apparaît dans l’application. Chaque retour arrive ici et dans la conversation, avec la page concernée.', l.length ? h('.stack', null, l.map(m => h('section.box', null, h('.line', null, avu(user(m.from), 's'), h('.g', null, h('b', null, user(m.from).name), h('small', null, [m.meta?.app, m.meta?.page, day(m.at) + ' ' + hour(m.at)].filter(Boolean).join(' · ')))), h('p', null, m.text), h('.acts', null, btn('Répondre', () => { go(m.conv); jump(m.id); replyTo(m); }, 'q', 'reply'))))) : h('.box', null, h('p.lead', null, 'Aucun retour pour l’instant.'))); };
let poll; const files = () => {
  if (!S.owner) return shell('Envoi direct', 'D’ordinateur à ordinateur, à la vitesse de votre réseau.', h('.box', null, h('p', null, 'Cet envoi part du programme installé sur un ordinateur. Dans une conversation, tu peux joindre un fichier jusqu’à 4 Go.')));
  clearTimeout(poll); const tick = async () => { if (S.tab !== 'code' || S.page !== 'files') return; const [r, t] = await Promise.all([link.ask('rx.status'), link.ask('tx.status')]); if (!r.err) S.rx = r; if (!t.err) S.tx = t; draw(); poll = setTimeout(tick, S.rx?.state === 'moving' || S.tx?.state === 'moving' ? 400 : 1200); }; poll = setTimeout(tick, S.rx ? 1000 : 0);
  const rx = S.rx || {}, tx = S.tx || {}, prog = p => [h('progress', { max: Math.max(1, p.total), value: p.done }), h('p', null, h('span.big', null, size(p.rate) + '/s'), `  ${size(p.done)} sur ${size(p.total)}`)];
  S.tk ??= h('input', { type: 'text', placeholder: '192.168.1.20:41234#XXXX-…', autocomplete: 'off', spellcheck: 'false' }); S.pt ??= h('input', { type: 'text', placeholder: 'C:\\Projets\\video.mp4', autocomplete: 'off', spellcheck: 'false' });
  return shell('Envoi direct', 'D’ordinateur à ordinateur, chiffré, à la vitesse de votre réseau. Une coupure ? L’envoi reprend où il en était.',
    h('section.box', null, h('h2', null, 'Recevoir'), !rx.state || rx.state === 'off' || rx.state === 'done' ? [rx.state === 'done' && h('p.live', null, 'Reçu et vérifié, ' + size(rx.p.total) + '. Le fichier est dans ton dossier de téléchargements DEVSKY.'), h('.acts', null, btn('Préparer une réception', () => run('rx.start').then(r => { if (!r.err) { S.rx = { state: 'waiting', ticket: r.ticket }; draw(); } }), '', 'down'))] :
      [rx.state === 'waiting' && [h('p', null, 'Donne ce ticket à la personne qui envoie :'), h('p.ticket', null, rx.ticket), rx.note && h('p.warn', null, rx.note), h('.acts', null, btn('Copier le ticket', () => copy(rx.ticket), '', 'copy'))], rx.state === 'asking' && [h('p', null, h('b', null, rx.offer.from), ` veut t’envoyer ${plural(rx.offer.files, 'fichier', 'fichiers')} (${size(rx.offer.bytes)}), dont « ${rx.offer.first} ».`), h('.acts', null, btn('Accepter', () => run('rx.answer', { yes: true })), btn('Refuser', () => run('rx.answer', { yes: false }), 'd'))], rx.state === 'moving' && prog(rx.p), h('.acts', null, btn('Arrêter', () => run('rx.stop').then(() => { S.rx = { state: 'off' }; draw(); }), 'q'))]),
    h('section.box', null, h('h2', null, 'Envoyer'), tx.state === 'moving' ? [prog(tx.p), h('.acts', null, btn('Annuler', () => run('tx.stop'), 'd'))] : [tx.state === 'done' && h('p.live', null, 'Envoyé et vérifié, ' + size(tx.p.total) + '.'), tx.state === 'failed' && h('p.warn', { role: 'alert' }, tx.note), h('label.f', null, 'Ticket reçu', S.tk), h('label.f', null, 'Fichier ou dossier sur cet ordinateur', S.pt), h('.acts', null, btn('Envoyer', async () => { const r = await run('tx.start', { ticket: S.tk.value, path: S.pt.value.replace(/^"|"$/g, ''), economy: economy() }); if (!r.err) { S.tx = { state: 'moving', p: { total: 1, done: 0, rate: 0 } }; draw(); } }, '', 'send'))]));
};

boot();
