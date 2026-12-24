// LDEVLINK237 — web/poll.js — sondages : créer, voter, voir qui a voté, clore.
// Chargé au premier sondage affiché ou créé.
import { h, icon, btn, dialog, flip } from './kit.js';

const votes = n => n ? `${n} ${n > 1 ? 'votes' : 'vote'}` : 'Aucun vote';
export const makePoll = ({ S, run, user, face, enqueue, latest }) => {
  const tally = m => { const v = m.meta.options.map((_, i) => m.votes?.[i] || []); return { v, all: new Set(v.flat()).size }; };
  const card = m => {
    const { v, all } = tally(m), shut = !!m.meta.closed, top = Math.max(...v.map(x => x.length));
    return h('.poll', { role: 'group', 'aria-label': 'Sondage : ' + m.text }, h('b', null, m.text), h('small', null, shut ? 'Sondage clos' : m.meta.multi ? 'Plusieurs réponses possibles' : 'Une seule réponse'),
      m.meta.options.map((o, i) => {
        const mine = v[i].includes(S.me), bar = h('i'); bar.style.width = all ? v[i].length / all * 100 + '%' : '0';
        return h('button.opt', { type: 'button', disabled: shut, class: shut && top && v[i].length === top ? 'top' : '', 'aria-pressed': String(mine), 'aria-label': `${o}, ${votes(v[i].length)}${mine ? ', ton choix' : ''}`, 'data-f': `${m.id}-${i}`,
          onclick: () => run('poll.vote', { msg: m.id, option: i, on: !mine }) }, bar, h('span.ck' + (m.meta.multi ? '.sq' : ''), null, mine && icon('check')), h('span.g', null, o), h('span.n', null, String(v[i].length)));
      }), h('button.pv', { type: 'button', onclick: () => detail(m.conv, m.id) }, all ? `${all} ${all > 1 ? 'participants' : 'participant'}, voir les votes` : 'Aucun vote, voir le détail'));
  };
  const detail = (conv, id) => {
    const m = latest(conv, id); if (!m || m.del) return; const { v } = tally(m), may = !m.meta.closed && (m.from === S.me || S.convs.get(conv).members.find(x => x.id === S.me)?.admin);
    const d = dialog('Votes', h('p.lead', null, m.text), m.meta.options.map((o, i) => h('.vote', null, h('.line', null, h('b.g', null, o), h('small', null, votes(v[i].length))), v[i].map(u => h('.line', null, face(user(u), 's'), h('span', null, user(u).name + (u === S.me ? ' (toi)' : '')))))),
      may && h('.box', null, h('p.lead', null, 'Clore arrête les votes pour tout le monde. On ne peut pas rouvrir un sondage.'), btn('Clore le sondage', async () => { const r = await run('poll.close', { msg: id }, 'Sondage clos'); if (!r.err) d.close(); }, 'q', 'lock')));
  };
  const form = conv => {
    const ask = h('input', { type: 'text', maxLength: 200, placeholder: 'On se retrouve quel jour ?' }), rows = h('.stack.opts'), err = h('p.warn', { role: 'alert', hidden: true }); let multi = false;
    const fail = (t, el) => { err.textContent = t; err.hidden = false; el.focus(); };
    // Une ligne vide attend toujours en bas, jusqu'à dix choix.
    const add = () => rows.append(h('input', { id: 'choix-' + (rows.children.length + 1), type: 'text', maxLength: 80, 'aria-label': 'Choix ' + (rows.children.length + 1), placeholder: 'Choix ' + (rows.children.length + 1), oninput: () => { err.hidden = true; if (rows.lastChild.value && rows.children.length < 10) add(); }, onkeydown: e => { if (e.key === 'Enter' && !e.isComposing) { e.preventDefault(); const n = e.target.nextElementSibling; if (n && e.target.value) n.focus(); else send(); } } }));
    const send = () => {
      const text = ask.value.trim(), options = [...rows.children].map(x => x.value.trim()).filter(Boolean);
      if (!text) return fail('Écris la question.', ask);
      if (options.length < 2) return fail('Il faut au moins deux choix.', [...rows.children].find(x => !x.value.trim()));
      if (new Set(options.map(o => o.toLowerCase())).size < options.length) return fail('Deux choix sont identiques.', rows.firstChild);
      enqueue({ conv, kind: 'poll', text, meta: { options, ...(multi && { multi: 1 }) } }); d.close();
    };
    add(); add(); add();
    const d = dialog('Nouveau sondage', h('label.f', null, 'Question', ask), h('label.f', { for: 'choix-1' }, 'Choix'), rows, flip('Plusieurs réponses', 'Chacun peut cocher plusieurs choix.', false, on => { multi = on; }), h('p.lead', null, 'Tout le monde dans la conversation voit qui a voté quoi.'), err, btn('Envoyer', send, '', 'send')); ask.focus();
  };
  return { card, form };
};
