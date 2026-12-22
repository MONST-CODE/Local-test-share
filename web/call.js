// LDEVLINK237 — web/call.js — appels et réunions en direct entre navigateurs.
// Chaque appareil envoie son image à chacun des autres (8 au plus). La voix passe
// d'abord : quand le débit baisse, l'image perd des images par seconde, puis de la
// définition ; un écran partagé garde sa netteté, car on doit pouvoir lire le code.
import { h, ib, clock, initials, toast } from './kit.js';
import { economy } from './net.js';

export class Call {
  constructor(link, conv, title, who, onEnd) { Object.assign(this, { link, conv, title, who, onEnd, peers: new Map(), began: Date.now(), mic: true, local: new MediaStream() }); }

  async start(video) {
    if (!navigator.mediaDevices) return 'Ce navigateur bloque le micro. Ouvre LDEVLINK237 avec l’adresse https de l’invitation.';
    try { this.local = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true, channelCount: 1 }, video: video && { width: 640, height: 480, frameRate: 20 } }); }
    catch (e) {
      if (e.name === 'NotFoundError' && !video) this.mic = false; // pas de micro : on peut au moins écouter.
      else if (e.name === 'NotFoundError') return this.start(false);
      else return e.name === 'NotAllowedError' ? 'Le micro est refusé. Autorise-le dans les réglages du navigateur, puis rappelle.' : 'Le micro est déjà utilisé par une autre application.';
    }
    const r = await this.link.ask('call.join', { conv: this.conv, video }); if (r.err) { this.stopTracks(); return r.err; }
    this.build(); for (const p of r.others) this.peer(p, true);
    this.tick = setInterval(() => this.stats(), 2000);
    if (navigator.wakeLock) navigator.wakeLock.request('screen').then(w => this.wake = w, () => {});
    return null;
  }

  peer(id, caller) {
    if (this.peers.has(id)) return this.peers.get(id);
    const pc = new RTCPeerConnection({ iceServers: [], bundlePolicy: 'max-bundle' }); // réseau local : aucun serveur extérieur contacté.
    const p = { pc, id, caller, making: false, ice: [], streams: new Map(), box: null }; this.peers.set(id, p);
    this.wire(p);
    // Trois voies fixes, dans cet ordre : voix, caméra, écran. Celui qui répond reprend celles de l'offre.
    if (caller) { [p.audio, p.video, p.screen] = ['audio', 'video', 'video'].map(k => pc.addTransceiver(k, { direction: 'sendrecv' })); this.attach(p); }
    return p;
  }

  wire(p) {
    const send = data => this.link.ask('signal', { peer: p.id, data });
    p.pc.onicecandidate = e => e.candidate && send({ ice: e.candidate.toJSON() });
    p.pc.onnegotiationneeded = async () => { if (!p.caller) return; try { p.making = true; await p.pc.setLocalDescription(); send({ sdp: this.tune(p.pc.localDescription) }); } catch { /* fermé */ } finally { p.making = false; } };
    p.pc.ontrack = e => { const i = p.pc.getTransceivers().indexOf(e.transceiver); p.streams.set(i, new MediaStream([e.track])); e.track.onmute = e.track.onunmute = () => this.draw(); this.draw(); };
    p.pc.onconnectionstatechange = () => { if (p.pc.connectionState === 'failed' && p.caller) p.pc.restartIce(); this.draw(); };
  }
  // Opus : silence non transmis (DTX), correction d'erreurs, débit adapté au mode économie.
  tune(d) {
    const pt = /a=rtpmap:(\d+) opus/i.exec(d.sdp)?.[1]; if (!pt) return { type: d.type, sdp: d.sdp };
    const line = `a=fmtp:${pt} minptime=20;useinbandfec=1;usedtx=1;stereo=0;maxaveragebitrate=${economy() ? 14000 : 28000}`;
    return { type: d.type, sdp: d.sdp.replace(new RegExp(`a=fmtp:${pt} [^\\r\\n]*`), line) };
  }
  attach(p) {
    const put = (t, track) => t?.sender.replaceTrack(track || null).catch(() => {});
    put(p.audio, this.local.getAudioTracks()[0]); put(p.video, this.local.getVideoTracks()[0]); put(p.screen, this.shared?.getVideoTracks()[0]);
    this.limits(p);
  }
  limits(p) {
    const n = Math.max(1, this.peers.size), eco = economy();
    for (const [t, rate, keep] of [[p.audio, eco ? 16e3 : 32e3], [p.video, (eco ? 150e3 : 900e3) / n, 'maintain-framerate'], [p.screen, (eco ? 350e3 : 3e6) / n, 'maintain-resolution']]) {
      if (!t) continue; const s = t.sender.getParameters(); if (!s.encodings?.length) continue;
      s.encodings[0].maxBitrate = Math.round(rate); if (keep) s.degradationPreference = keep; else s.encodings[0].priority = s.encodings[0].networkPriority = 'high';
      if (t === p.screen) s.encodings[0].maxFramerate = eco ? 5 : 15;
      t.sender.setParameters(s).catch(() => {});
    }
  }

  async signal(id, data) {
    const p = this.peer(id, false), pc = p.pc;
    try {
      if (data.sdp) {
        if (data.sdp.type === 'offer' && (p.making || pc.signalingState !== 'stable') && p.caller) return;
        await pc.setRemoteDescription(data.sdp);
        for (const c of p.ice.splice(0)) await pc.addIceCandidate(c);
        if (data.sdp.type === 'offer') {
          const t = pc.getTransceivers(); [p.audio, p.video, p.screen] = t; t.forEach(x => x.direction = 'sendrecv'); this.attach(p);
          await pc.setLocalDescription(); this.link.ask('signal', { peer: id, data: { sdp: this.tune(pc.localDescription) } });
        }
        this.limits(p);
      } else if (data.ice) { if (pc.remoteDescription) await pc.addIceCandidate(data.ice); else p.ice.push(data.ice); }
      else if ('screen' in data) { p.sharing = data.screen; this.draw(); }
      else if ('cam' in data) { p.cam = data.cam; this.draw(); }
    } catch (e) { console.warn('appel', e.name); }
  }
  tell(data) { for (const id of this.peers.keys()) this.link.ask('signal', { peer: id, data }); }
  members(list) {
    const ids = new Set(list.map(x => x.peer)); this.list = list;
    for (const [id, p] of this.peers) if (!ids.has(id)) { p.pc.close(); this.peers.delete(id); }
    for (const p of this.peers.values()) this.limits(p);
    // Un nouveau venu ne sait pas encore ce que je partage.
    setTimeout(() => { if (this.shared) this.tell({ screen: true }); if (this.local.getVideoTracks().length) this.tell({ cam: true }); }, 600);
    this.draw();
  }

  build() {
    this.title_ = h('b.ell', null, this.title); this.sub = h('small', null, 'Connexion…'); this.tiles = h('.tiles');
    this.bMic = ib('mic', 'Couper le micro', () => this.toggleMic()); this.bCam = ib('video', 'Allumer la caméra', () => this.toggleCam());
    this.bScr = navigator.mediaDevices.getDisplayMedia ? ib('screen', 'Partager mon écran', () => this.toggleScreen()) : null;
    this.el = h('.call', { role: 'dialog', 'aria-label': 'Appel ' + this.title }, h('header', null, h('div', null, this.title_, this.sub), ib('shrink', 'Réduire', () => this.el.classList.toggle('min'))), this.tiles,
      h('.ctl', null, this.bMic, this.bCam, this.bScr, ib('hang', 'Raccrocher', () => this.end(), { class: 'end' })));
    document.body.append(this.el); this.paint(); this.draw(); this.el.querySelector('.ctl button').focus();
  }
  paint() {
    const set = (b, on, a, c) => { if (!b) return; b.classList.toggle('on', on); b.setAttribute('aria-pressed', on); b.title = b.ariaLabel = on ? a : c; };
    set(this.bMic, !this.mic, 'Réactiver le micro', 'Couper le micro'); set(this.bCam, !!this.local.getVideoTracks().length, 'Éteindre la caméra', 'Allumer la caméra'); set(this.bScr, !!this.shared, 'Arrêter le partage d’écran', 'Partager mon écran');
  }
  toggleMic() { this.mic = !this.mic; this.local.getAudioTracks().forEach(t => t.enabled = this.mic); this.paint(); }
  async toggleCam() {
    const v = this.local.getVideoTracks()[0];
    if (v) { v.stop(); this.local.removeTrack(v); } else try { const s = await navigator.mediaDevices.getUserMedia({ video: { width: 640, height: 480, frameRate: 20 } }); this.local.addTrack(s.getVideoTracks()[0]); } catch { toast('La caméra n’est pas disponible.'); return; }
    for (const p of this.peers.values()) this.attach(p); this.tell({ cam: !v }); this.paint(); this.draw();
  }
  async toggleScreen() {
    if (this.shared) { this.shared.getTracks().forEach(t => t.stop()); this.shared = null; }
    else try { this.shared = await navigator.mediaDevices.getDisplayMedia({ video: { frameRate: 15 } }); const t = this.shared.getVideoTracks()[0]; t.contentHint = 'detail'; t.onended = () => this.shared && this.toggleScreen(); } catch { return; }
    for (const p of this.peers.values()) this.attach(p); this.tell({ screen: !!this.shared }); this.paint(); this.draw();
  }

  tile(key, name, color, stream, kind, muted, mark = name) {
    let t = [...this.tiles.children].find(x => x.dataset.key === key);
    if (!t) { t = h('.tile', null, h('.av.l', { class: 'c' + color }, initials(mark)), h('video', { autoplay: true, playsInline: true, muted: !!muted }), h('.nm', null, name)); t.dataset.key = key; this.tiles.append(t); }
    const v = t.querySelector('video'); v.hidden = !stream; if (v.srcObject !== (stream || null)) v.srcObject = stream || null;
    t.classList.toggle('screen', kind === 'screen'); t.keep = true; return t;
  }
  draw() {
    if (!this.tiles) return; [...this.tiles.children].forEach(t => t.keep = false);
    if (this.shared) this.tile('me-s', 'Ton écran', 7, this.shared, 'screen', true);
    const cam = this.local.getVideoTracks()[0]; this.stream ??= new MediaStream(); this.stream.getTracks().forEach(t => t !== cam && this.stream.removeTrack(t)); if (cam) this.stream.addTrack(cam);
    this.tile('me', 'Toi', this.who(null).color, cam && this.stream, 'cam', true, this.who(null).name);
    for (const { peer, user } of this.list || []) {
      const p = this.peers.get(peer); if (!p) continue; const u = this.who(user);
      if (p.sharing && p.streams.get(2)) this.tile(peer + 's', 'Écran de ' + u.name, u.color, p.streams.get(2), 'screen', true);
      p.box = this.tile(peer + 'c', u.name, u.color, p.cam ? p.streams.get(1) : null, 'cam', true);
      if (p.streams.get(0) && !p.sound) { p.sound = h('audio', { autoplay: true }); p.sound.srcObject = p.streams.get(0); this.el.append(p.sound); p.sound.play().catch(() => {}); }
    }
    [...this.tiles.children].forEach(t => t.keep || t.remove());
  }
  async stats() {
    const states = [...this.peers.values()].map(p => p.pc.connectionState); let weak = false;
    for (const p of this.peers.values()) try { for (const s of (await p.pc.getStats()).values()) if (s.type === 'inbound-rtp' && s.kind === 'audio') { p.box?.classList.toggle('talk', (s.audioLevel || 0) > .02); const lost = s.packetsLost - (p.lost || 0), got = s.packetsReceived - (p.got || 0); p.lost = s.packetsLost; p.got = s.packetsReceived; if (got > 20 && lost / (got + lost) > .08) weak = true; } } catch { /* fermé */ }
    this.sub.textContent = !this.peers.size ? 'En attente des autres' : states.includes('connected') ? clock(Date.now() - this.began) + (weak ? ' · réseau faible, la voix passe en premier' : '') : 'Connexion…';
  }
  stopTracks() { this.local.getTracks().forEach(t => t.stop()); this.shared?.getTracks().forEach(t => t.stop()); this.shared = null; }
  end(silent) { if (!silent) this.link.ask('call.leave'); clearInterval(this.tick); this.peers.forEach(p => p.pc.close()); this.peers.clear(); this.stopTracks(); this.wake?.release(); this.el?.remove(); this.onEnd(); }
}
