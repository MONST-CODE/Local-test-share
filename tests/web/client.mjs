// LDEVLINK237 — tests/web/client.mjs — client minimal du nœud, pour les essais.
// Aucune dépendance : Node.js 22 ou plus. Les certificats sont auto-signés.
process.env.NODE_TLS_REJECT_UNAUTHORIZED = '0';
process.removeAllListeners('warning');
export const json = async (base, path, body, headers = {}) => { const r = await fetch(base + path, { method: 'POST', headers: { 'Content-Type': 'application/json', ...headers }, body: JSON.stringify(body) }); return { status: r.status, ...(await r.json().catch(() => ({}))) }; };
export class Client {
  constructor(base, token, dispatcher) { this.base = base; this.dispatcher = dispatcher; this.token = token; this.n = 1; this.wait = new Map(); this.events = []; this.rev = 0; this.convs = new Map(); this.msgs = new Map(); this.users = new Map(); this.waiters = []; }
  static async enter(base, path, body, name) { const r = await json(base, path, { ...body, name }); if (!r.token) throw Error('entrée refusée : ' + JSON.stringify(r)); return new Client(base, r.token).open(); }
  open() {
    return new Promise((ok, no) => {
      const ws = this.ws = new WebSocket(this.base.replace('http', 'ws') + '/ws', { headers: { Origin: this.base }, ...(this.dispatcher && { dispatcher: this.dispatcher }) });
      ws.onopen = () => ws.send(JSON.stringify({ token: this.token, since: this.rev }));
      ws.onerror = () => no(Error('websocket')); ws.onclose = () => { this.closed = true; no(Error('fermé')); for (const w of this.wait.values()) w({ err: 'coupé', cut: true }); this.wait.clear(); };
      ws.onmessage = e => {
        const m = JSON.parse(e.data); if (m.re) { this.wait.get(m.re)?.(m); this.wait.delete(m.re); return; }
        if (m.d) { this.rev = m.d.rev; m.d.users.forEach(u => this.users.set(u.id, u)); m.d.convs.forEach(c => this.convs.set(c.id, c)); for (const id of this.convs.keys()) if (!m.d.ids.includes(id)) this.convs.delete(id); m.d.msgs.forEach(x => this.msgs.set(x.id, x)); }
        if (m.t === 'hello') { this.me = m.me; this.peer = m.peer; this.hello = m; this.closed = false; ok(this); }
        this.events.push(m); this.waiters = this.waiters.filter(w => !w(m));
      };
    });
  }
  ask(op, body = {}) { const id = this.n++; return new Promise(ok => { this.wait.set(id, ok); this.ws.send(JSON.stringify({ id, op, ...body })); }); }
  until(test, ms = 5000) { const old = this.events.find(test); if (old) return Promise.resolve(old); return new Promise((ok, no) => { const t = setTimeout(() => no(Error('attente dépassée')), ms); this.waiters.push(m => test(m) && (clearTimeout(t), ok(m), true)); }); }
  async file(conv, name, mime, data) { const r = await this.ask('file', { conv, name, mime, size: data.length }); if (r.err) throw Error(r.err); const p = await fetch(`${this.base}/api/file/${r.file}?at=0`, { method: 'PUT', headers: { Authorization: 'Bearer ' + this.token }, body: data }); if (!p.ok) throw Error('envoi ' + p.status + await p.text()); return r.file; }
  close() { this.ws.close(); }
}
