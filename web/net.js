// DEVSKY — web/net.js — liaison avec le nœud, file d'attente, fichiers.
export const bytes = { down: 0, up: 0 };
export const token = () => localStorage.getItem('ldv.token');
export const setToken = t => t ? localStorage.setItem('ldv.token', t) : localStorage.removeItem('ldv.token');
export const economy = () => localStorage.getItem('ldv.eco') === '1';

export const pref = (k, d = true) => { const v = localStorage.getItem('ldv.' + k); return v === null ? d : v === '1'; };

export const post = async (path, body) => {
  let r; try { r = await fetch(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }); }
  catch { return { err: 'Pas de connexion. Vérifie que tu es sur le même réseau, puis réessaie.' }; }
  try { return await r.json(); } catch { return { err: 'Réponse illisible.' }; }
};

export class Link extends EventTarget {
  #ws; #n = 1; #wait = new Map(); #delay = 500; #timer; #beat;
  rev = 0; up = false;
  open() {
    clearTimeout(this.#timer);
    if (this.#ws && this.#ws.readyState < 2) return;
    const ws = this.#ws = new WebSocket(location.origin.replace('http', 'ws') + '/ws');
    ws.onopen = () => ws.send(JSON.stringify({ token: token(), since: this.rev }));
    ws.onmessage = e => {
      bytes.down += e.data.length + 60; const m = JSON.parse(e.data);
      if (m.re) { const w = this.#wait.get(m.re); this.#wait.delete(m.re); if (w) { clearTimeout(w.t); w.ok(m); } return; }
      if (m.d) this.rev = m.d.rev;
      if (m.t === 'hello') { this.up = true; this.#delay = 500; }
      this.dispatchEvent(new CustomEvent('event', { detail: m }));
    };
    ws.onclose = () => {
      if (this.#ws !== ws) return;
      this.#ws = null; const was = this.up; this.up = false;
      for (const w of this.#wait.values()) { clearTimeout(w.t); w.ok({ err: 'Connexion coupée.', cut: true }); } this.#wait.clear();
      if (was) this.dispatchEvent(new CustomEvent('event', { detail: { t: 'down' } }));
      if (!token()) return;
      // Attente croissante avec une part de hasard : tous les téléphones ne reviennent pas à la même seconde.
      this.#timer = setTimeout(() => this.open(), this.#delay * (.7 + Math.random() * .6)); this.#delay = Math.min(this.#delay * 1.7, 15000);
    };
  }
  retry() { this.#delay = 500; this.open(); }
  close() { clearTimeout(this.#timer); const w = this.#ws; this.#ws = null; w?.close(); this.up = false; }
  ask(op, body = {}) {
    if (!this.up) return Promise.resolve({ err: 'Pas de connexion.', cut: true });
    const id = this.#n++, text = JSON.stringify({ id, op, ...body }); bytes.up += text.length + 60;
    return new Promise(ok => {
      // Pas de réponse : la liaison est morte même si le système l'ignore encore.
      const t = setTimeout(() => { if (this.#wait.delete(id)) { ok({ err: 'Pas de réponse.', cut: true }); this.#ws?.close(); } }, 20000);
      this.#wait.set(id, { ok, t }); this.#ws.send(text);
    });
  }
}

const auth = () => ({ Authorization: 'Bearer ' + token() });
const pause = ms => new Promise(r => setTimeout(r, ms));

// Envoi par morceaux, repris exactement où il s'était arrêté. La taille des
// morceaux suit le débit mesuré : environ deux secondes de travail à chaque fois.
export const upload = async (id, blob, onProgress, signal) => {
  let at = 0, part = 128 * 1024, fails = 0;
  while (at < blob.size) {
    if (signal.aborted) throw new DOMException('annulé', 'AbortError');
    const chunk = blob.slice(at, at + part), t = performance.now();
    try {
      const r = await fetch(`/api/file/${id}?at=${at}`, { method: 'PUT', headers: auth(), body: chunk, signal });
      const j = await r.json();
      if (r.status === 409 && 'have' in j) { at = j.have; if (j.done) break; continue; }
      if (r.status === 409) { if (++fails > 20) throw Error(j.err || 'Envoi refusé.'); await pause(500); continue; }
      if (!r.ok) throw Object.assign(Error(j.err || 'Envoi refusé.'), { fatal: true });
      at = j.have; bytes.up += chunk.size; fails = 0; onProgress(at / blob.size);
      const s = (performance.now() - t) / 1000; part = Math.round(Math.min(8 * 1024 * 1024, Math.max(32 * 1024, chunk.size / s * 2)));
    } catch (e) {
      if (e.name === 'AbortError' || e.fatal || ++fails > 40) throw e;
      part = Math.max(32 * 1024, part >> 1); await pause(Math.min(500 * fails, 5000));
      try { const s = await (await fetch(`/api/file/${id}/state`, { headers: auth(), signal })).json(); if ('have' in s) at = s.have; } catch { /* toujours coupé : nouvel essai */ }
    }
  }
};

const cache = new Map(); // id -> adresse locale ; les plus anciennes sont libérées.
// `open` : déchiffre sur l'appareil (conversation secrète) avant l'affichage.
export const blobUrl = async (file, mime, open) => {
  if (cache.has(file.id)) return cache.get(file.id);
  const r = await fetch('/api/file/' + file.id, { headers: auth() }); if (!r.ok) throw Error('indisponible');
  const b = await r.blob(); bytes.down += b.size;
  const u = URL.createObjectURL(open ? await open(await b.arrayBuffer()) : new Blob([b], { type: mime })); cache.set(file.id, u);
  if (cache.size > 80) { const [k, v] = cache.entries().next().value; cache.delete(k); URL.revokeObjectURL(v); }
  return u;
};
// Photos de profil : petites, gardées jusqu'à la fermeture. Rend l'adresse si elle est déjà là.
const faces = new Map();
export const face = (id, ready) => {
  if (!faces.has(id)) { faces.set(id, null); fetch('/api/file/' + id, { headers: auth() }).then(async r => { if (!r.ok) throw 0; const b = await r.blob(); bytes.down += b.size; faces.set(id, URL.createObjectURL(new Blob([b], { type: 'image/webp' }))); ready(); }).catch(() => setTimeout(() => faces.delete(id), 10000)); }
  return faces.get(id);
};
export const cached = id => cache.has(id);
