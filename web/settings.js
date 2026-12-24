// DEVSKY — web/settings.js — paramètres : profil, apparence, notifications,
// données, confidentialité, appareils, avancé. Chaque rubrique dit ce qui est vrai
// sur CET appareil et ce qui suit le compte partout.
import { h, icon, ib, btn, size, day, hour, clock, copy, dialog, flip, toast } from './kit.js';
import { bytes, economy, pref } from './net.js';

const setPref = (k, v) => localStorage.setItem('ldv.' + k, v ? '1' : '0');
const look = { get theme() { return localStorage.getItem('ldv.theme') || 'auto'; }, set theme(v) { if (v === 'auto') localStorage.removeItem('ldv.theme'); else localStorage.setItem('ldv.theme', v); window.ldvLook(); } };
const host = () => window.chrome?.webview; // présent seulement dans l'application Windows.

export const makeSettings = ctx => {
  const { S, run, link, me, user, face, title, convs, close } = ctx;
  const page = (head, text, ...body) => h('.page.set', null, h('div', null, h('.line', null, ib('back', 'Retour', close, { class: 'back' }), h('h1', null, head)), text && h('p.lead', null, text), body));
  const box = (head, text, ...body) => h('section.box', null, head && h('h2', null, head), text && h('p.lead', null, text), body);
  const val = (label, value) => h('.line', null, h('span', null, label), h('span.val.g', null, value));

  // Une photo de profil tient dans un seul message : carrée, 256 points, moins de 40 Ko.
  const portrait = async file => {
    const b = await createImageBitmap(file), s = Math.min(b.width, b.height), c = h('canvas'); c.width = c.height = 256;
    c.getContext('2d').drawImage(b, (b.width - s) / 2, (b.height - s) / 2, s, s, 0, 0, 256, 256);
    for (const q of [.85, .7, .5, .3]) { let out = await new Promise(r => c.toBlob(r, 'image/webp', q)); if (out?.type !== 'image/webp') out = await new Promise(r => c.toBlob(r, 'image/jpeg', q)); if (out && out.size < 40000) return new Promise(r => { const f = new FileReader(); f.onload = () => r(f.result.split(',')[1]); f.readAsDataURL(out); }); }
    throw Error('trop lourde');
  };

  const profile = () => {
    const u = me(), name = h('input', { type: 'text', value: u.name, maxLength: 48, autocomplete: 'name' }), about = h('input', { type: 'text', value: u.about || '', maxLength: 100, placeholder: 'Étudiante en L3, joignable le soir' });
    let col = u.color; const pic = h('div'), drop = btn('Retirer la photo', async () => { const r = await run('photo', { data: '' }, 'Photo retirée'); if (!r.err) drop.hidden = true; }, 'q');
    const pick = h('input', { type: 'file', accept: 'image/*', hidden: true, onchange: async () => { const f = pick.files[0]; pick.value = ''; if (!f) return; let data; try { data = await portrait(f); } catch { return toast('Cette image est illisible. Essaie une photo JPEG ou PNG.'); } const r = await run('photo', { data }, 'Photo enregistrée'); if (!r.err) drop.hidden = false; } });
    const cols = h('.acts', { role: 'group', 'aria-label': 'Couleur' }, [...Array(8).keys()].map(i => h('button.av.s', { type: 'button', class: 'c' + i, 'aria-label': 'Couleur ' + (i + 1), 'aria-pressed': i === col ? 'true' : 'false', onclick: () => { col = i; [...cols.children].forEach((x, j) => { x.setAttribute('aria-pressed', j === i); x.replaceChildren(...(j === i ? [icon('check')] : [])); }); } }, i === col && icon('check'))));
    drop.hidden = !u.photo;
    const el = page('Profil', 'Ce que les personnes de ton groupe voient de toi.', h('section.box.form', null, h('.who2', null, pic, h('.acts', null, btn('Choisir une photo', () => pick.click(), '', 'image'), drop, pick)),
      h('label.f', null, 'Ton nom', name), h('label.f', null, 'Présentation', about, h('small', null, 'Facultatif, 100 caractères au plus.')), h('div', null, h('b', null, 'Couleur'), h('p.lead', null, 'Derrière tes initiales, et pour ton nom dans les groupes.'), cols),
      h('.acts', null, btn('Enregistrer', async () => { const a = await run('rename', { name: name.value, color: col }); if (a.err) return; const b = await run('about', { text: about.value }); if (!b.err) toast('Profil enregistré'); }))));
    el.refresh = () => pic.replaceChildren(face(me(), 'l')); el.refresh(); return el;
  };

  const looks = () => {
    const kinds = [['light', 'Clair', ''], ['dark', 'Sombre', 'dk'], ['auto', 'Automatique', 'au']];
    const set = h('.looks', { role: 'radiogroup', 'aria-label': 'Thème' }, kinds.map(([k, t, c]) => h('button', { type: 'button', role: 'radio', 'aria-checked': look.theme === k ? 'true' : 'false', onclick: () => { look.theme = k; [...set.children].forEach((b, i) => b.setAttribute('aria-checked', kinds[i][0] === k)); } }, h('span.mini', { class: c, 'aria-hidden': 'true' }, h('i.l'), h('span.r', null, h('i'), h('i'))), t)));
    set.onkeydown = e => { const d = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key]; if (!d) return; e.preventDefault(); const l = [...set.children], b = l[(l.indexOf(document.activeElement) + d + 3) % 3]; b.focus(); b.click(); };
    const now = +localStorage.getItem('ldv.text') || 100, out = h('span.val', null, now + ' %'), range = h('input', { type: 'range', min: '80', max: '150', step: '10', value: String(now), 'aria-label': 'Taille du texte', oninput: () => { out.textContent = range.value + ' %'; }, onchange: () => { localStorage.setItem('ldv.text', range.value); window.ldvLook(); } });
    return page('Apparence', 'Réglé sur cet appareil seulement.', box('Thème', 'Automatique suit le réglage de ton appareil.', set), box('Taille du texte', null, h('.range', null, h('b', { 'aria-hidden': 'true' }, 'A'), range, h('b', { 'aria-hidden': 'true' }, 'A')), out,
      h('.bub.demo', null, h('p', null, 'On se retrouve à 18 h devant la bibliothèque ?'), h('.meta', null, '17:42'))));
  };

  const bell = () => {
    const el = page('Notifications', 'Les sons et les alertes se règlent sur chaque appareil. Le silence d’une conversation suit ton compte partout.');
    const state = () => host() ? 'granted' : 'Notification' in window ? Notification.permission : 'none';
    const top = h('div'), draw = () => { const p = state(); top.replaceChildren(box('Sur cet appareil', null,
      p === 'default' && h('.line', null, h('.g', null, 'Ton navigateur demande ton accord pour afficher des alertes.'), btn('Autoriser', () => Notification.requestPermission().then(draw))),
      p === 'denied' && h('p.warn', null, 'Les alertes sont bloquées par ton navigateur. Autorise-les dans les réglages du site, à gauche de l’adresse.'), p === 'none' && h('p.lead', null, 'Ce navigateur n’affiche pas d’alertes.'),
      flip('Alertes', 'Quand l’application n’est pas devant toi', pref('alert'), v => setPref('alert', v), p !== 'granted'), flip('Montrer le texte du message', 'Sinon, l’alerte dit seulement qui écrit', pref('peek'), v => setPref('peek', v), p !== 'granted'),
      flip('Son', 'Un son court à l’arrivée d’un message', pref('sound'), v => { setPref('sound', v); if (v) ctx.chime(); }),
      flip('Ne pas déranger', 'Aucun son, aucune alerte, aucune sonnerie d’appel. Les messages arrivent normalement.', pref('dnd', false), v => setPref('dnd', v)))); };
    const all = h('div'); el.refresh = () => { const f = document.activeElement?.closest?.('[data-c]')?.dataset.c; all.replaceChildren(box('Conversations', 'Une conversation en silence ne sonne pas et n’affiche pas d’alerte, sauf si quelqu’un t’y mentionne avec @ton prénom.', convs().length ? convs().map(c => { const s = flip(title(c), null, !c.muted, (v, i) => run('mute', { conv: c.id, on: !v }).then(r => { if (r.err) i.checked = !v; })); s.dataset.c = c.id; return s; }) : h('p.lead', null, 'Aucune conversation pour l’instant.'))); if (f) all.querySelector(`[data-c="${f}"] input`)?.focus(); };
    el.firstChild.append(top, all); draw(); el.refresh(); return el;
  };

  const kindOf = m => m.meta?.voice ? 'voice' : /^image\//.test(m.file.mime) ? 'photo' : 'file';
  const data = () => {
    const el = page('Données et stockage'), use = h('div'), own = h('div'), list = h('div'), traffic = h('p.lead', null, `Depuis l’ouverture : ${size(bytes.down)} reçus et ${size(bytes.up)} envoyés, hors appels.`);
    const K = [['photo', 'Photos'], ['voice', 'Messages vocaux'], ['file', 'Fichiers']];
    const load = async () => {
      const r = await link.ask('storage'); if (r.err) return use.replaceChildren(box('Tes conversations', r.err)); const total = K.reduce((n, [k]) => n + r.use[k].bytes, 0);
      use.replaceChildren(box('Tes conversations', total ? `${size(total)} de pièces jointes, dont ${size(r.use.mine)} envoyés par toi.` : 'Aucune pièce jointe pour l’instant.', total > 0 && h('.meter', { 'aria-hidden': 'true' }, K.map(([k], i) => { const b = h('i', { class: 'k' + i }); b.style.flex = r.use[k].bytes / total; b.hidden = !r.use[k].bytes; return b; })), K.map(([k, t], i) => h('.line', null, h('.dot', { class: 'k' + i }), h('.g', null, t), h('span.val', null, `${r.use[k].n} · ${size(r.use[k].bytes)}`)))));
      if (!S.owner) return; const o = await link.ask('own.info'); if (o.err) return;
      own.replaceChildren(box('Sur cet ordinateur', 'Il garde les messages et les fichiers de tout le groupe.', val('Messages', size(o.journal)), val('Fichiers', size(o.files)), val('Espace libre', size(o.free)),
        h('.line', null, h('.g', null, 'Envois abandonnés', h('small', null, 'Restes d’envois interrompus depuis plus d’un jour. Aucun fichier d’une conversation n’est touché.')), btn('Nettoyer', async () => { const c = await run('own.clean'); if (!c.err) { toast(c.freed ? size(c.freed) + ' libérés' : 'Rien à nettoyer'); load(); } }, 'q'))));
    };
    const place = p => /^[A-Z]:/i.test(p) ? p.replaceAll('/', '\\') : p, when = t => `${day(t).toLowerCase()} à ${hour(t)}`, vault = h('div'); let slow;
    const where = (head, text, go, then, old = '') => { const i = h('input', { type: 'text', value: old, placeholder: 'E:\\', spellcheck: false, autocapitalize: 'off' }), err = h('p.warn', { role: 'alert', hidden: true }), d = dialog(head, h('p.lead', null, text), h('label.f', null, 'Dossier', i), err, h('.acts', null, btn(go, async () => { err.hidden = true; const r = await then(i.value.trim(), d); if (r?.err) { err.textContent = r.err; err.hidden = false; i.focus(); } }), btn('Annuler', () => d.close(), 'q'))); i.focus(); };
    const restore = () => where('Restaurer une sauvegarde', 'Indique le disque ou le dossier qui contient la sauvegarde. Rien ne change avant ton accord.', 'Vérifier', async (p, d) => {
      const r = await link.ask('own.restore', { place: p }); if (r.err) return r; d.close();
      const s = dialog('Restaurer cette sauvegarde ?', h('p', null, `Groupe de ${r.owner} : ${r.people} ${r.people > 1 ? 'personnes' : 'personne'}, ${r.messages} ${r.messages > 1 ? 'messages' : 'message'}${r.last ? ', le dernier ' + when(r.last) : ''}.`), r.missing > 0 && h('p.warn', null, `${r.missing} ${r.missing > 1 ? 'fichiers manquent' : 'fichier manque'} dans cette sauvegarde.`), h('p.lead', null, 'Elle remplacera les messages de cet ordinateur au prochain démarrage. Ceux d’aujourd’hui seront gardés dans un dossier à part.'),
        h('.acts', null, btn('Restaurer au prochain démarrage', async () => { s.close(); const x = await run('own.restore', { place: p, go: true }); if (!x.err) dialog('C’est prêt', h('p', null, 'Quitte DEVSKY, puis rouvre-le : la sauvegarde sera en place.')); }, 'd'), btn('Annuler', () => s.close(), 'q')));
    });
    const save = async () => {
      if (!S.owner) return; const o = await link.ask('own.info'); if (o.err) return; const b = o.backup; clearTimeout(slow); if (b.running && el.isConnected) slow = setTimeout(save, 700);
      const choose = () => where('Où garder la sauvegarde ?', 'Choisis une clé USB ou un disque externe. La sauvegarde contient tous les messages en clair : garde-la en lieu sûr.', 'Sauvegarder', async (p, d) => { const r = await link.ask('own.backup', { place: p }); if (r.err) return r; d.close(); save(); }, place(b.place));
      vault.replaceChildren(box('Sauvegarde', b.place ? null : 'Sans sauvegarde, une panne de cet ordinateur ferait perdre les messages de tout le groupe.',
        b.place && h('.line', null, h('.g', null, b.running ? 'Copie en cours : ' + size(b.done) : b.at ? 'Dernière sauvegarde : ' + when(b.at) : 'Pas encore sauvegardé', h('.path', null, place(b.place)), h('small', null, 'Ensuite une fois par jour, quand ce disque est branché et l’application ouverte.'))),
        b.error && h('p.warn', { role: 'alert' }, b.error),
        h('.acts', null, b.place ? [btn('Sauvegarder maintenant', () => run('own.backup').then(save), '', 'down'), btn('Changer de disque', choose, 'q'), btn('Arrêter', () => run('own.backup.off', {}, 'Sauvegarde automatique arrêtée. Les copies déjà faites restent.').then(save), 'q')] : btn('Choisir un disque', choose, '', 'down'), btn('Restaurer', restore, 'q'))));
      if (b.running) for (const x of vault.querySelectorAll('.acts button')) x.disabled = true;
    };
    S.tick = () => el.isConnected && save();
    let mode = 'all', items = [], more = false; const modes = [['all', 'Tout'], ['mine', 'Envoyés'], ['photo', 'Photos'], ['voice', 'Vocaux'], ['file', 'Fichiers']];
    const fetchMore = async first => { const want = mode, r = await link.ask('files', { mine: mode === 'mine', kind: ['photo', 'voice', 'file'].includes(mode) ? mode : '', before: first ? 0 : items.at(-1).id }); if (want !== mode) return; if (r.err) return toast(r.err); items = first ? r.msgs : [...items, ...r.msgs]; more = r.msgs.length === 40; draw(); };
    const name = m => m.meta?.voice ? 'Message vocal, ' + clock(m.meta.ms || 0) : kindOf(m) === 'photo' ? m.text || 'Photo' : m.file.name;
    const open = m => { const c = S.convs.get(m.conv), can = m.from === S.me || c?.members.find(x => x.id === S.me)?.admin, act = (ic, t, f, d) => h('button', { type: 'button', class: d ? 'd' : '', onclick: () => { dl.close(); f(); } }, icon(ic), t);
      const dl = dialog(name(m), h('p.lead', null, `${size(m.file.size)}, ${m.from === S.me ? 'envoyé par toi' : 'de ' + user(m.from).name}, ${day(m.at)} à ${hour(m.at)}`), h('.menu', null, act('chat', 'Voir dans la conversation', () => ctx.show(m)), act('down', 'Télécharger', () => ctx.save(m.file, m)), can && act('bin', 'Supprimer pour tout le monde', () => { const s = dialog('Supprimer ce fichier ?', h('p.lead', null, 'Il disparaît de la conversation pour tout le monde. C’est définitif.'), h('.acts', null, btn('Supprimer', async () => { s.close(); const r = await run('delete', { msg: m.id }, 'Supprimé'); if (!r.err) { items = items.filter(x => x !== m); draw(); load(); } }, 'd'), btn('Annuler', () => s.close(), 'q'))); }, true))); };
    const draw = () => list.replaceChildren(box('Fichiers envoyés et reçus', null, h('.chips', { role: 'group', 'aria-label': 'Filtrer les fichiers' }, modes.map(([k, t]) => h('button', { type: 'button', 'aria-pressed': k === mode ? 'true' : 'false', onclick: () => { mode = k; items = []; draw(); fetchMore(true); } }, t))),
      items.length ? h('div', null, items.map(m => h('button.row', { type: 'button', onclick: () => open(m) }, h('.fi', null, icon({ photo: 'image', voice: 'mic', file: 'file' }[kindOf(m)])), h('.b', null, h('.n', null, h('b', null, name(m)), h('time', null, day(m.at, true))), h('.p', null, h('span', null, `${size(m.file.size)}, ${m.from === S.me ? 'toi' : user(m.from).name}${S.convs.get(m.conv)?.group || m.from === S.me ? ', ' + title(S.convs.get(m.conv)) : ''}`)))))) : h('p.lead', null, 'Rien ici pour l’instant.'), more && h('.acts', null, btn('Voir plus', () => fetchMore(false), 'q'))));
    el.firstChild.append(box('Économie', null, flip('Mode économie', 'Photos à la demande, voix et images allégées. Réglé sur cet appareil.', economy(), v => { setPref('eco', v); ctx.eco(); }), traffic), vault, use, list, own); draw(); load(); save(); fetchMore(true); return el;
  };

  const safe = () => {
    const el = page('Confidentialité'), top = h('div'), bl = h('div');
    el.refresh = () => {
      if (!top.contains(document.activeElement)) top.replaceChildren(box('Présence', null, flip('Montrer quand je suis en ligne', 'Si tu le caches, tu ne vois plus non plus quand les autres sont en ligne.', !S.hidden, (v, i) => run('hide', { on: !v }).then(r => { if (r.err) i.checked = !v; }))));
      bl.replaceChildren(box('Personnes bloquées', S.blocked.size ? 'Vous ne pouvez plus vous écrire en tête-à-tête.' : 'Tu n’as bloqué personne. Pour bloquer quelqu’un, ouvre sa conversation, puis ses détails.', [...S.blocked].map(id => h('.line', null, face(user(id), 's'), h('.g', null, user(id).name), btn('Débloquer', () => run('block', { user: id, on: false }, user(id).name + ' est débloqué'), 'q')))));
    };
    el.firstChild.append(top, bl, box('Ce qui est protégé', null,
      h('.line', null, icon('lock'), h('.g', null, h('b', null, 'Sur le réseau'), h('small', null, 'Chaque échange entre un appareil et l’ordinateur qui héberge est chiffré (TLS 1.3).'))),
      h('.line', null, icon('disk'), h('.g', null, h('b', null, 'Sur l’ordinateur qui héberge'), h('small', null, 'Messages et fichiers sont chiffrés sur le disque (AES-256). La clé est protégée par le compte Windows : un disque copié ou volé ne se lit pas.'))),
      h('.line', null, icon('shield'), h('.g', null, h('b', null, 'Conversations secrètes'), h('small', null, 'Chiffrées de bout en bout entre deux appareils. Même la personne qui héberge ne peut pas les lire. Démarre-en une depuis « Nouvelle conversation ».'))),
      h('p.lead', null, 'Dans une conversation ordinaire, le programme qui héberge déchiffre les messages pour les distribuer : la personne qui contrôle cet ordinateur pourrait techniquement les lire. Pour un secret, utilise une conversation secrète.'))); el.refresh(); return el;
  };

  const devices = () => {
    const el = page('Appareils', 'Un appareil que tu ne reconnais pas ? Déconnecte-le : il perd l’accès tout de suite.'), out = h('div'); el.firstChild.append(out);
    const load = async () => {
      const r = await link.ask('devices'); if (r.err) return out.replaceChildren(box(null, r.err)); const here = r.list.find(d => d.here), rest = r.list.filter(d => !d.here).sort((a, b) => b.seen - a.seen);
      const when = t => t ? 'Vu ' + (day(t) === 'Aujourd’hui' ? 'aujourd’hui à ' + hour(t) : day(t) === 'Hier' ? 'hier' : 'le ' + new Date(t).toLocaleDateString('fr', { day: 'numeric', month: 'long' })) : 'Connecté avant cette version';
      const line = d => h('.line', null, icon(/Android|iPhone|iPad/.test(d.name) ? 'phone' : 'screen'), h('.g', null, h('b', null, d.name), h('small', null, d.here ? 'Connecté en ce moment' : when(d.seen))), !d.here && btn('Déconnecter', async () => { const x = await run('device.off', { device: d.id }, d.name + ' est déconnecté'); if (!x.err) load(); }, 'q'));
      out.replaceChildren(h('.stack', null, box('Cet appareil', null, here && line(here), !host() && h('.acts', null, btn('Se déconnecter ici', () => { const d = dialog('Se déconnecter ?', h('p.lead', null, S.owner ? 'Pour revenir, relance DEVSKY sur cet ordinateur.' : 'Pour revenir, il te faudra un code depuis un autre de tes appareils. Sans autre appareil connecté, tu perds l’accès à ce compte.'), h('.acts', null, btn('Se déconnecter', () => { d.close(); ctx.logout(); }, 'd'), btn('Annuler', () => d.close(), 'q'))); }, 'd'))),
        box('Autres appareils', rest.length ? null : 'Ton compte n’est ouvert nulle part ailleurs.', rest.map(line), h('.acts', null, btn('Ajouter un appareil', ctx.device, '', 'plus'), rest.length > 1 && btn('Déconnecter tous les autres', async () => { const x = await run('devices.off', {}, 'Les autres appareils sont déconnectés'); if (!x.err) load(); }, 'd')))));
    }; load(); return el;
  };

  const advanced = () => {
    const el = page('Avancé'), out = h('div'); el.firstChild.append(out, box('Version', null, val('DEVSKY', S.version), val('Interface', host() ? 'Application Windows' : 'Navigateur')));
    const load = async () => {
      if (!S.owner) return out.replaceChildren(box('Réseau', 'Ces réglages se font sur l’ordinateur qui héberge le groupe.', val('Hébergé à', location.host)));
      const o = await link.ask('own.info'); if (o.err) return out.replaceChildren(box('Réseau', o.err)); const folder = (t, p, what) => h('.line', null, h('.g', null, t, h('.path', null, /^[A-Z]:/i.test(p) ? p.replaceAll('/', '\\') : p)), o.open && btn('Ouvrir', () => run('own.open', { what }), 'q'));
      out.replaceChildren(h('.stack', null, box('Réseau', null, o.lan ? h('.line', null, h('.g', null, 'Adresse pour les autres appareils', h('.path', null, o.lan)), ib('copy', 'Copier l’adresse', () => copy(o.lan))) : h('p.warn', null, o.note), val('Port sur cet ordinateur', String(o.port)), h('details', null, h('summary', null, 'Empreinte du certificat'), h('p.ticket', null, (S.print.match(/.{1,4}/g) || ['aucune']).join(' ')))),
        box('Dossiers', null, folder('Réception de l’envoi direct', o.downloads, 'downloads'), folder('Messages et fichiers du groupe', o.data, 'data'), val('Chiffrement sur le disque', o.vault ? 'AES-256, clé protégée par ' + (o.vault === 'DPAPI' ? 'le compte Windows' : 'les droits du fichier') : 'Désactivé : OpenSSL introuvable')), box('Par Internet', null, h('.line', null, icon('lock'), h('.g', null, 'Fermé pour l’instant', h('small', null, 'DEVSKY marche sur le même réseau. L’ouverture demande un serveur et un nom de domaine.'))))));
    }; S.tick = () => el.isConnected && load(); load(); return el;
  };
  return { me: profile, look: looks, bell, data, safe, dev: devices, adv: advanced };
};
