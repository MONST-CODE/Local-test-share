// DEVSKY — web/more.js — fenêtres secondaires, chargées au premier usage :
// transférer, sondage, messages enregistrés, épingles, lecture, émojis, messages
// éphémères, réglages de groupe, vérification d'une conversation secrète.
import { h, icon, ib, btn, dialog, day, hour, uid, flip, toast } from './kit.js';

export const TTL = [[0, 'Désactivés'], [30e3, '30 secondes'], [3e5, '5 minutes'], [36e5, '1 heure'], [864e5, '1 jour'], [6048e5, '1 semaine']];
export const ttlName = ms => TTL.find(t => t[0] === ms)?.[1] || Math.round(ms / 1000) + ' s';
const EMOJI = '👍 👎 ❤️ 🔥 🎉 😂 🤣 😊 😍 🥰 😘 😎 🤔 😮 😢 😭 😡 🙏 👏 🙌 💪 🤝 👀 💯 ✅ ❌ ⭐ 🚀 💡 🎯 🐛 ☕ 🍕 🎂 🎁 🌍 🇨🇲 ⚽ 🏆 💰 📌 📎 ✍️ 🤯 😴 🥳 😇 🤗'.split(' ');

export const make = ctx => {
  const { S, run, link, user, title, gist, go, jump, enqueue, avu, avc, recent } = ctx;
  const row = (c, extra) => h('label.tick', null, extra, avc(c, 's'), h('span.g', null, title(c)));

  const forward = m => {
    const all = recent().filter(c => !c.secret && (!c.locked || c.members.find(x => x.id === S.me)?.admin)), find = h('input', { type: 'search', placeholder: 'Rechercher', 'aria-label': 'Rechercher une conversation' });
    const picks = all.map(c => { const k = h('input', { type: 'checkbox' }); k.conv = c.id; const r = row(c, k); r.dataset.t = title(c).toLowerCase(); return [k, r]; }), box = h('.pick', null, picks.map(p => p[1]));
    find.oninput = () => picks.forEach(([, r]) => { r.hidden = !r.dataset.t.includes(find.value.trim().toLowerCase()); });
    const go1 = btn('Transférer', async () => { const convs = picks.filter(p => p[0].checked).map(p => p[0].conv); if (!convs.length) return toast('Choisis au moins une conversation.'); if (convs.length > 10) return toast('10 conversations au plus.'); go1.disabled = true; const r = await run('forward', { msg: m.id, convs, cid: uid() }, convs.length > 1 ? 'Transféré dans ' + convs.length + ' conversations' : 'Transféré'); go1.disabled = false; if (!r.err) d.close(); }, '', 'fwd');
    const d = dialog('Transférer', h('.quote', null, h('b', null, user(m.from).name), h('span', null, gist(m))), find, all.length ? box : h('p.lead', null, 'Aucune autre conversation.'), go1); find.focus();
  };

  const poll = conv => {
    const q = h('input', { type: 'text', maxLength: 300, placeholder: 'On se retrouve quand ?' }), list = h('.stack'), multi = h('input', { type: 'checkbox' });
    const add = v => { if (list.children.length >= 10) return; const i = h('input', { type: 'text', maxLength: 100, value: v || '', placeholder: 'Réponse ' + (list.children.length + 1), 'aria-label': 'Réponse ' + (list.children.length + 1) }); list.append(i); more.hidden = list.children.length >= 10; return i; };
    const more = btn('Ajouter une réponse', () => add()?.focus(), 'q', 'plus'); add(); add();
    const d = dialog('Nouveau sondage', h('label.f', null, 'Question', q), h('div', null, h('b', null, 'Réponses'), list), more, h('label.tick', null, multi, h('span', null, 'Plusieurs réponses possibles')),
      btn('Envoyer le sondage', () => { const opts = [...list.children].map(i => i.value.trim()).filter(Boolean); if (!q.value.trim()) return q.focus(); if (opts.length < 2) return toast('Il faut au moins deux réponses.'); enqueue({ conv, kind: 'poll', text: q.value.trim(), meta: { opts, multi: multi.checked } }); d.close(); }, '', 'poll'));
    q.focus();
  };

  const saved = async () => {
    const out = h('div', null, h('p.lead', null, 'Chargement…')), d = dialog('Messages enregistrés', h('p.lead', null, 'Tes favoris, visibles de toi seul. Enregistre un message depuis son menu.'), out);
    const load = async () => {
      const r = await link.ask('saved'); if (r.err) return out.replaceChildren(h('p.warn', null, r.err));
      out.replaceChildren(...(r.msgs.length ? r.msgs.map(m => h('.line', null, h('button.row', { type: 'button', onclick: () => { d.close(); go(m.conv); jump(m.id); } }, h('.b', null, h('.n', null, h('b', null, user(m.from).name), h('time', null, day(m.at, true))), h('.p', null, h('span', null, (S.convs.has(m.conv) ? title(S.convs.get(m.conv)) + ' · ' : '') + gist(m))))),
        ib('x', 'Retirer des messages enregistrés', async () => { const x = await run('save', { msg: m.id, on: false }); if (!x.err) load(); }))) : [h('p.lead', null, 'Rien pour l’instant.')]));
    }; load(); return d;
  };

  const pins = c => {
    const admin = !c.group || c.members.find(x => x.id === S.me)?.admin, msgs = [...(c.pins || [])].reverse();
    const d = dialog('Messages épinglés', msgs.length ? msgs.map(id => { const m = S.msgs.get(c.id)?.get(id); return h('.line', null, h('button.row', { type: 'button', onclick: () => { d.close(); jump(id); } }, h('.fi', null, icon('pin')), h('.b', null, h('b', null, m ? user(m.from).name : 'Message'), h('.p', null, h('span', null, m ? gist(m) : 'Toucher pour le retrouver')))), admin && ib('x', 'Détacher', () => { d.close(); run('pin', { msg: id, on: false }, 'Détaché'); })); }) : h('p.lead', null, 'Aucun message épinglé.'));
  };

  // Qui a lu : chacun a une position de lecture ; le message est lu si elle le dépasse.
  const info = m => {
    const c = S.convs.get(m.conv), others = c.members.filter(x => x.id !== m.from), read = others.filter(x => x.read >= m.id), wait = others.filter(x => x.read < m.id);
    const part = (head, l) => l.length > 0 && h('div', null, h('b', null, head), l.map(x => h('.line', null, avu(user(x.id), 's'), h('.g', null, user(x.id).name))));
    dialog('Informations', h('p.lead', null, `Envoyé ${day(m.at).toLowerCase()} à ${hour(m.at)}` + (m.edited ? `, modifié à ${hour(m.edited)}` : '') + (m.ttl ? '. Message éphémère.' : '.')), part('Lu par', read), part('Pas encore lu', wait));
  };

  const emoji = m => { const d = dialog('Réagir', h('.grid', null, EMOJI.map(e => h('button', { type: 'button', 'aria-label': 'Réagir avec ' + e, onclick: () => { d.close(); run('react', { msg: m.id, emoji: e, on: !m.react?.[e]?.includes(S.me) }); } }, e)))); };

  const timer = c => {
    const d = dialog('Messages éphémères', h('p.lead', null, 'Les nouveaux messages s’effacent pour tout le monde après cette durée, fichiers compris. Les messages déjà envoyés ne changent pas.'),
      h('.menu', { role: 'radiogroup' }, TTL.map(([v, t]) => h('button', { type: 'button', role: 'radio', 'aria-checked': (c.ttl || 0) === v ? 'true' : 'false', onclick: async () => { const r = await run('conf', { conv: c.id, ttl: v }); if (!r.err) d.close(); } }, icon((c.ttl || 0) === v ? 'check' : 'timer'), t))));
  };

  const group = c => {
    const about = h('textarea', { rows: 3, maxLength: 300, placeholder: 'De quoi parle ce groupe ?' }); about.value = c.about || ''; let locked = !!c.locked;
    const d = dialog('Réglages du groupe', h('label.f', null, 'Description', about), flip('Groupe d’annonces', 'Seuls les administrateurs écrivent. Les autres lisent et réagissent.', locked, v => { locked = v; }),
      btn('Enregistrer', async () => { const r = await run('conf', { conv: c.id, about: about.value, locked }, 'Réglages enregistrés'); if (!r.err) d.close(); }));
  };

  const verify = async c => {
    const p = await (await ctx.sec()).print(c);
    dialog('Chiffrement de bout en bout', h('p.lead', null, `Les messages de cette conversation sont chiffrés sur ton appareil et ne peuvent être lus que sur celui de ${title(c)}. Même l’ordinateur qui héberge ne voit que du chiffré.`),
      h('p.fp', { 'aria-label': 'Empreinte en émojis' }, p.emoji.join(' ')), h('p.ticket', null, p.code),
      h('p.lead', null, `Comparez ces émojis côte à côte, ou lisez-vous le code. S’ils sont identiques sur vos deux appareils, personne ne s’est glissé entre vous.`));
  };

  const place = c => {
    const act = (ic, t, f) => h('button', { type: 'button', onclick: () => { d.close(); f(); } }, icon(ic), t);
    const d = dialog(title(c), h('.menu', null, act('pin', c.pinned ? 'Désépingler' : 'Épingler en haut', () => run('place', { conv: c.id, pin: !c.pinned, archive: false })),
      act('box', c.archived ? 'Sortir des archives' : 'Archiver', () => run('place', { conv: c.id, pin: false, archive: !c.archived }, c.archived ? null : 'Archivée. Elle revient à l’arrivée d’un message.')),
      act(c.muted ? 'bell' : 'quiet', c.muted ? 'Réactiver les notifications' : 'Mettre en silence', () => run('mute', { conv: c.id, on: !c.muted })),
      c.unread > 0 && act('read', 'Marquer comme lu', () => { const l = [...(S.msgs.get(c.id)?.keys() || [])]; if (l.length) run('read', { conv: c.id, upto: Math.max(...l) }); })));
  };
  return { forward, poll, saved, pins, info, emoji, timer, group, verify, place };
};
