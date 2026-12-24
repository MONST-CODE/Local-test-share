// LDEVLINK237 — web/status.js — statuts de 24 heures : regarder, répondre, publier.
// Chargé au premier usage. Une photo n'est téléchargée que lorsqu'on ouvre le statut.
import { h, icon, ib, btn, hour, day, size, uid, dialog, toast } from './kit.js';
import { blobUrl, upload, economy } from './net.js';

export const makeStatus = ({ S, link, run, user, people, face, shrink, enqueue, redraw, of }) => {
  const when = s => { const d = day(s.at); return (d === 'Hier' ? 'Hier à ' : '') + hour(s.at); };

  // ---- regarder : suite de statuts d'une personne, puis de la suivante ----
  const view = (order, who) => {
    let turn = order.indexOf(who), list = of(who), at = Math.max(0, list.findIndex(s => !s.seen)), t = null, frame = 0, spent = 0, last = 0, hold = false, paused = false, ready = false;
    const bars = h('.st-bars', { 'aria-hidden': 'true' }), head = h('.st-who'), stage = h('.st-stage'), foot = h('.st-foot');
    const pauseB = ib('pause', 'Mettre en pause', () => { paused = !paused; pauseB.replaceChildren(icon(paused ? 'play' : 'pause')); pauseB.ariaLabel = pauseB.title = paused ? 'Reprendre' : 'Mettre en pause'; });
    const d = h('dialog.st', { 'aria-label': 'Statuts' }, h('.st-top', null, bars, h('.st-line', null, head, pauseB, ib('x', 'Fermer', () => d.close()))),
      h('.st-mid', null, ib('back', 'Statut précédent', () => step(-1), { class: 'st-side' }), stage, ib('go', 'Statut suivant', () => step(1), { class: 'st-side' })), foot);
    const step = n => {
      if (at + n >= 0 && at + n < list.length) { at += n; return show(); }
      if (turn + n < 0) { spent = 0; return; }
      turn += n; while (order[turn] !== undefined && !of(order[turn]).length) turn += n;
      if (order[turn] === undefined) return n > 0 ? d.close() : (turn = 0, spent = 0);
      list = of(order[turn]); at = n > 0 ? Math.max(0, list.findIndex(s => !s.seen)) : list.length - 1; show();
    };
    const show = () => {
      const s = t = list[at], u = user(s.user), mine = s.user === S.me; spent = 0; ready = !s.file; hold = false;
      bars.replaceChildren(...list.map((_, i) => { const b = h('b'); b.style.width = i < at ? '100%' : '0'; return h('i', null, b); }));
      head.replaceChildren(face(u, 's'), h('div', null, h('b.ell', null, mine ? 'Mon statut' : u.name), h('small', null, `${when(s)}, ${at + 1} sur ${list.length}`)));
      stage.className = 'st-stage' + (s.file ? '' : ' c' + s.color);
      if (s.file) {
        const i = h('img', { alt: s.text || 'Photo de ' + (mine ? 'mon statut' : u.name) }), wait = h('p', { role: 'status' }, 'Chargement, ' + size(s.file.size)); stage.replaceChildren(wait);
        blobUrl(s.file, s.file.mime).then(x => { if (t !== s) return; i.onload = () => { ready = true; }; i.src = x; stage.replaceChildren(i, s.text && h('p.st-cap', null, s.text)); }, () => { if (t === s) { wait.textContent = 'Photo indisponible pour l’instant.'; ready = true; } });
      } else stage.replaceChildren(h('p', { class: s.text.length > 140 ? 'long' : '' }, s.text));
      if (mine) footMine(s); else {
        const box = h('input', { type: 'text', maxLength: 2000, placeholder: 'Répondre à ' + u.name, 'aria-label': 'Répondre à ' + u.name, onfocus: () => { hold = true; }, onblur: () => { hold = !!box.value; } });
        foot.replaceChildren(h('form.st-reply', { onsubmit: async e => {
          e.preventDefault(); const text = box.value.trim(); if (!text) return; const r = await run('direct', { user: s.user }); if (!r.conv) return;
          enqueue({ conv: r.conv, kind: 'text', text, meta: { status: s.text.slice(0, 60) || 'Photo' } }); box.value = ''; box.blur(); hold = false; toast('Réponse envoyée à ' + u.name);
        } }, box, h('button.ib.go', { type: 'submit', 'aria-label': 'Envoyer' }, icon('send'))));
        if (!s.seen) { s.seen = true; link.ask('status.view', { status: s.id }); redraw(); }
      }
    };
    const footMine = s => {
      const n = s.views?.length || 0;
      foot.replaceChildren(h('.st-mine', null, btn(!s.views ? 'Vues masquées' : n ? `Vu par ${n} ${n > 1 ? 'personnes' : 'personne'}` : 'Pas encore vu', () => {
        hold = true; const w = dialog(s.views ? 'Vu par' : 'Vues masquées', s.views ? n ? s.views.map(v => h('.line', null, face(user(v.user), 's'), h('.g', null, user(v.user).name), h('small', null, hour(v.at)))) : h('p.lead', null, 'Personne ne l’a encore ouvert.') : h('p.lead', null, 'Tu caches ta présence, donc tu ne vois pas qui regarde tes statuts. Ce choix se change dans Confidentialité.'),
          n > 0 && h('p.lead', null, 'Une personne qui cache sa présence n’apparaît pas ici.'), s.except && h('p.lead', null, `Caché à ${s.except} ${s.except > 1 ? 'personnes' : 'personne'}.`)); w.addEventListener('close', () => { hold = false; });
      }, 'q', 'people'), btn('Supprimer', async () => { hold = true; const r = await run('status.delete', { status: s.id }, 'Statut supprimé'); hold = false; if (r.err) return; S.status.delete(s.id); redraw(); list = of(s.user); if (!list.length) return d.close(); at = Math.min(at, list.length - 1); show(); }, 'd', 'bin')));
    };
    const tick = now => {
      frame = requestAnimationFrame(tick); const dt = Math.min(100, now - last); last = now;
      if (!t || hold || paused || !ready || document.hidden || d !== [...document.querySelectorAll('dialog[open]')].at(-1)) return;
      const total = t.file ? 6000 : Math.min(12000, 4000 + t.text.length * 45); spent += dt; const b = bars.children[at]?.firstChild; if (b) b.style.width = Math.min(100, spent / total * 100) + '%';
      if (spent >= total) step(1);
    };
    d.addEventListener('keydown', e => { if (e.target.tagName === 'INPUT') return; if (e.key === 'ArrowRight') { e.preventDefault(); step(1); } if (e.key === 'ArrowLeft') { e.preventDefault(); step(-1); } });
    // Toucher : à gauche, revenir ; ailleurs, avancer. Garder le doigt posé met en pause.
    let down = 0; stage.onpointerdown = () => { down = performance.now(); hold = true; }; stage.onpointercancel = stage.onpointerleave = () => { if (down) { down = 0; hold = false; } };
    stage.onpointerup = e => { if (!down) return; const long = performance.now() - down > 350; down = 0; hold = false; if (!long) { const b = stage.getBoundingClientRect(); step(e.clientX - b.left < b.width / 3 ? -1 : 1); } };
    const live = () => { if (t?.user === S.me && S.status.has(t.id)) { t = list[at] = S.status.get(t.id); footMine(t); } }; S.look = live;
    d.addEventListener('close', () => { cancelAnimationFrame(frame); S.look = null; t = null; d.remove(); redraw(); });
    document.body.append(d); d.showModal(); pauseB.focus({ focusVisible: false }); show(); last = performance.now(); frame = requestAnimationFrame(tick);
  };

  // ---- publier ----
  const make = () => {
    let color = Number(localStorage.getItem('ldv.stcolor')) || 0, photo = null, cid = uid(), sent = 0, busy = false; const ctl = new AbortController();
    const hidden = new Set(JSON.parse(localStorage.getItem('ldv.sthide') || '[]')), others = people();
    const text = h('textarea', { rows: 4, maxLength: 480, 'aria-label': 'Texte du statut', placeholder: 'Quoi de neuf ?', oninput: () => { err.hidden = true; } }), pad = h('.st-pad', null, text), err = h('p.warn', { role: 'alert', hidden: true }), bar = h('progress', { max: 1, value: 0, hidden: true, 'aria-label': 'Envoi' });
    const names = ['Cuivre', 'Violet', 'Bleu vert', 'Vert', 'Grenat', 'Bleu', 'Ocre', 'Brun'], dots = h('.st-dots', { role: 'radiogroup', 'aria-label': 'Couleur du fond' }, names.map((n, i) => h('button', { type: 'button', role: 'radio', class: 'c' + i, 'aria-label': n, title: n, onclick: () => { color = i; paint(); } })));
    const pick = h('input', { type: 'file', accept: 'image/*', hidden: true, onchange: async () => { const f = pick.files[0]; pick.value = ''; if (!f) return; try { const small = await shrink(f, economy() ? 900 : 1440, economy() ? .5 : .72); drop(); photo = { blob: small.blob, url: URL.createObjectURL(small.blob) }; sent = 0; paint(); } catch { fail('Cette image est illisible.'); } } });
    const drop = () => { if (photo) URL.revokeObjectURL(photo.url); photo = null; sent = 0; };
    const swap = btn('Photo', () => { if (photo) { drop(); paint(); } else pick.click(); }, 'q', 'image'), go = btn('Publier', () => publish(), '', 'send'), sum = h('summary'), fail = m => { err.textContent = m; err.hidden = false; };
    const paint = () => {
      err.hidden = true;
      pad.className = 'st-pad' + (photo ? ' ph' : ' c' + color); pad.replaceChildren(...(photo ? [h('img', { src: photo.url, alt: 'Aperçu' })] : []), text); text.placeholder = photo ? 'Ajouter une légende' : 'Quoi de neuf ?'; text.rows = photo ? 2 : 4; dots.hidden = !!photo;
      [...dots.children].forEach((b, i) => { b.setAttribute('aria-checked', i === color); b.tabIndex = i === color ? 0 : -1; }); swap.lastChild.textContent = photo ? 'Retirer la photo' : 'Photo'; go.lastChild.textContent = photo ? 'Publier, ' + size(photo.blob.size) : 'Publier';
      const n = others.filter(u => hidden.has(u.id)).length; sum.textContent = n ? `Caché à ${n} ${n > 1 ? 'personnes' : 'personne'}` : 'Visible par tout le groupe';
    };
    dots.onkeydown = e => { const n = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key]; if (!n) return; e.preventDefault(); color = (color + n + 8) % 8; paint(); dots.children[color].focus(); };
    const publish = async () => {
      if (busy) return; err.hidden = true; if (!photo && !text.value.trim()) { fail('Écris quelque chose ou choisis une photo.'); return text.focus(); }
      busy = go.disabled = swap.disabled = true; let r;
      try {
        if (photo && !sent) { r = await link.ask('file', { conv: 0, name: 'statut.webp', mime: photo.blob.type, size: photo.blob.size }); if (r.err) throw Error(r.err); bar.hidden = false; await upload(r.file, photo.blob, p => { bar.value = p; }, ctl.signal); sent = r.file; }
        // Même identifiant à chaque essai : une coupure ne publie jamais deux fois.
        r = await link.ask('status.post', { cid, text: text.value, color, file: sent, except: others.filter(u => hidden.has(u.id)).map(u => u.id) }); if (r.err) throw Error(r.cut ? 'Pas de connexion. Ton statut est gardé ici, réessaie au retour du réseau.' : r.err);
        localStorage.setItem('ldv.stcolor', color); localStorage.setItem('ldv.sthide', JSON.stringify([...hidden])); d.close(); toast('Statut publié pour 24 heures');
      } catch (e) { if (e.name !== 'AbortError') fail(e.message); } finally { busy = go.disabled = swap.disabled = false; bar.hidden = true; }
    };
    const d = dialog('Nouveau statut', pad, dots, others.length > 0 && h('details', null, sum, h('p.lead', null, 'Décoche les personnes qui ne doivent pas le voir. Elles ne seront pas prévenues.'), others.map(u => { const c = h('input', { type: 'checkbox', checked: !hidden.has(u.id), onchange: () => { if (c.checked) hidden.delete(u.id); else hidden.add(u.id); paint(); } }); return h('label.tick', null, c, face(u, 's'), h('span', null, u.name)); })), pick, err, bar, h('.acts', null, go, swap));
    d.addEventListener('close', () => { ctl.abort(); drop(); }); paint(); text.focus();
  };
  return { view, make };
};
