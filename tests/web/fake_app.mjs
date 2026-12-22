// Application factice à plusieurs ports, comme un vrai projet web : une page,
// une API appelée depuis la page, un canal en direct, et une « base de données ».
import http from 'http'; import net from 'net'; import crypto from 'crypto';
export const start = async ({ page = 0, api = 0, db = 0 } = {}) => {
  const seen = [], listen = (s, p) => new Promise((ok, no) => { s.once('error', no); s.listen(p, '127.0.0.1', () => ok(s.address().port)); });
  const base = net.createServer(s => { s.on('data', () => s.write('BASE\n')); s.on('error', () => {}); }); const dbPort = await listen(base, db);
  const link = net.connect(dbPort, '127.0.0.1'); link.on('error', () => {}); // l'API garde sa base ouverte.
  const back = http.createServer((q, r) => { seen.push(['api', q.method, q.url, q.headers]); let b = ''; q.on('data', d => b += d).on('end', () => { r.setHeader('Content-Type', 'application/json'); r.setHeader('Set-Cookie', 'api=1; Path=/'); r.end(JSON.stringify({ articles: 3, recu: b })); }); });
  back.on('upgrade', (q, s) => { seen.push(['ws', q.url, q.headers]); const a = crypto.createHash('sha1').update(q.headers['sec-websocket-key'] + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64'); s.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${a}\r\n\r\n`); s.write(Buffer.from([0x81, 7, ...Buffer.from('bonjour')])); s.on('error', () => {}); });
  const apiPort = await listen(back, api);
  const front = http.createServer((q, r) => {
    seen.push(['page', q.method, q.url, q.headers]);
    if (q.url === '/gros') { r.setHeader('Content-Type', 'application/octet-stream'); for (let i = 0; i < 64; i++) r.write(Buffer.alloc(65536, i)); return r.end(); } // envoi en morceaux
    if (q.url === '/boutique.js') { r.setHeader('Content-Type', 'text/javascript'); return r.end(`const n=document.getElementById('n'),w=document.getElementById('w');fetch('http://localhost:${apiPort}/articles',{method:'POST',body:'salut',credentials:'include'}).then(r=>r.json()).then(j=>n.textContent=j.articles+' articles en stock',e=>n.textContent='Articles indisponibles');const s=new WebSocket('ws://127.0.0.1:${apiPort}/direct');s.onmessage=e=>w.textContent='Direct : '+e.data;s.onerror=()=>w.textContent='Direct indisponible'`); }
    if (q.url === '/ailleurs') { r.statusCode = 302; r.setHeader('Location', `http://localhost:${front.address().port}/`); return r.end(); }
    r.setHeader('Content-Type', 'text/html; charset=utf-8'); r.setHeader('Set-Cookie', 'panier=42; Path=/; HttpOnly'); r.setHeader('Content-Security-Policy', `default-src 'none'; script-src 'self'; style-src 'unsafe-inline'; connect-src http://localhost:${apiPort} ws://127.0.0.1:${apiPort}`);
    r.end(`<!doctype html><html lang="fr"><head><meta charset="utf-8"><title>Boutique Sika</title></head><body style="font-family:system-ui;padding:32px;background:#1f6f78;color:#fff"><h1>Boutique Sika</h1><p id="n">Chargement des articles…</p><p id="w">Canal en direct…</p></body></html>`.replace('</body>', '<script src="/boutique.js"></script></body>'));
  });
  const pagePort = await listen(front, page);
  return { page: pagePort, api: apiPort, db: dbPort, seen, stop() { link.destroy(); base.close(); back.close(); front.close(); front.closeAllConnections(); back.closeAllConnections(); } };
};
if (process.argv[2] === 'run') console.log(await start({ page: 3000, api: 5400, db: 5432 }).then(a => `page ${a.page}, api ${a.api}, base ${a.db}`));
