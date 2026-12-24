// DEVSKY — Hub.swift — l'état de la messagerie sur l'iPhone, tenu à jour par les
// événements du nœud. Même protocole que la page web et l'application Android :
// identifiant par envoi (aucun doublon après une coupure), « tout depuis rev N » au
// retour, file d'attente hors réseau.
import Foundation
import SwiftUI

struct User: Identifiable { let id: Int64; let name: String; let color: Int; var about = ""; var gone = false }
struct Member { let id: Int64; let read: Int64; let admin: Bool; let key: String?; let dev: String? }
struct Conv: Identifiable {
    let id: Int64; let group: Bool; let title: String; let members: [Member]; let unread: Int64; let muted: Bool
    let secret: Bool; let locked: Bool; let pins: [Int64]; let pinned: Bool; let archived: Bool; let ttl: Int64; let about: String
}
struct FileRef { let id: Int64; var name: String; var mime: String; var size: Int64; var nonce: String? }
struct Msg: Identifiable {
    let id: Int64; let conv: Int64; let from: Int64; let at: Int64; let rev: Int64
    var kind: String; var text: String; let del: Bool; let reply: Int64; let edited: Bool; var meta: JSON
    var file: FileRef?; let react: [String: [Int64]]; let votes: [Int: [Int64]]; let ttl: Int64; var locked = false
}
/// Statut de 24 heures. `until` : heure locale de fin, calculée avec `left` (l'horloge du téléphone peut être fausse).
struct Status: Identifiable { let id: Int64; let user: Int64; let color: Int; let at: Int64; let until: Date; let text: String; let file: FileRef?; var seen: Bool; let except: Int; let views: [(Int64, Int64)]? }
struct Call { let conv: Int64; let peers: [Int64] }
struct Pending: Identifiable { let cid: String; let conv: Int64; let kind: String; let text: String; let reply: Int64; let meta: JSON?; var err: String?; var sealed = false; var id: String { cid } }

func uid() -> String { hex((0..<12).map { _ in UInt8.random(in: 0...255) }) }
private func lists(_ j: JSON?) -> [String: [Int64]] { (j ?? [:]).reduce(into: [:]) { $0[$1.key] = ($1.value as? [Any] ?? []).compactMap { ($0 as? NSNumber)?.int64Value } } }

func parseUser(_ j: JSON) -> User { User(id: j.int("id"), name: j.str("name"), color: Int(j.int("color")), about: j.str("about"), gone: j.bool("gone")) }
func parseConv(_ j: JSON) -> Conv {
    let ms = (j.list("members") as? [JSON] ?? []).map { m in
        Member(id: m.int("id"), read: m.int("read"), admin: m.bool("admin"), key: m["key"] as? String, dev: m["dev"] as? String)
    }
    return Conv(id: j.int("id"), group: j.bool("group"), title: j.str("title"), members: ms, unread: j.int("unread"), muted: j.bool("muted"),
                secret: j.bool("secret"), locked: j.bool("locked"), pins: j.ids("pins"), pinned: j.bool("pinned"), archived: j.bool("archived"), ttl: j.int("ttl"), about: j.str("about"))
}
func parseMsg(_ j: JSON) -> Msg {
    let f = j.map("file")
    return Msg(id: j.int("id"), conv: j.int("conv"), from: j.int("from"), at: j.int("at"), rev: j.int("rev"), kind: j["kind"] as? String ?? "text", text: j.str("text"),
               del: j.bool("del"), reply: j.int("reply"), edited: j["edited"] != nil, meta: j.map("meta") ?? [:],
               file: f.map { FileRef(id: $0.int("id"), name: $0.str("name"), mime: $0.str("mime"), size: $0.int("size")) },
               react: lists(j.map("react")), votes: lists(j.map("votes")).reduce(into: [:]) { $0[Int($1.key) ?? -1] = $1.value }, ttl: j.int("ttl"))
}

@MainActor
final class Hub: ObservableObject {
    let keep = Keep()
    private(set) var link: Link?
    @Published var me: Int64 = 0
    @Published var device = ""
    @Published var online = false
    @Published var signedOut: String?
    @Published var users: [Int64: User] = [:]
    @Published var convs: [Int64: Conv] = [:]
    @Published var msgs: [Int64: Msg] = [:]
    @Published var present: Set<Int64> = []
    @Published var typing: [Int64: Set<Int64>] = [:]
    @Published var queue: [Pending] = []
    @Published var saved: [Int64] = []
    @Published var hidden = false
    @Published var note: String? // message bref, comme les « toasts » de la page web.
    @Published var statuses: [Int64: Status] = [:]
    @Published var calls: [Int64: Call] = [:]
    @Published var blocked: [Int64] = []
    private var clear: [Int64: (Int64, Msg)] = [:]
    private var flying: Set<String> = []

    func user(_ id: Int64) -> User { users[id] ?? User(id: id, name: "Quelqu’un", color: 7) }
    func other(_ c: Conv) -> User { user(c.members.first { $0.id != me }?.id ?? 0) }
    func title(_ c: Conv) -> String { c.group ? c.title : other(c).name }
    func thread(_ conv: Int64) -> [Msg] { msgs.values.filter { $0.conv == conv }.sorted { $0.id < $1.id } }
    func last(_ c: Conv) -> Int64 { msgs.values.filter { $0.conv == c.id }.map(\.id).max() ?? c.id }
    func recent() -> [Conv] { convs.values.sorted { $0.pinned != $1.pinned ? $0.pinned : last($0) > last($1) } }

    func start() {
        guard let origin = keep.origin, let pin = keep.pin else { return }
        link?.close()
        let keep = self.keep
        link = Link(origin: origin, pin: pin, token: { keep.token }) { [weak self] in self?.on($0) }
        link?.open()
    }
    func stop() { link?.close(); link = nil; online = false }

    private func on(_ e: JSON) {
        switch e.str("t") {
        case "hello":
            me = e.int("me"); device = e.str("device"); online = true; if let d = e.map("d") { absorb(d) }
            calls = [:]; (e.list("calls") as? [JSON] ?? []).forEach(call); flush()
        case "call": call(e)
        case "statuses": statuses = [:]; told(e.list("list") as? [JSON])
        case "net":
            note = e.str("lan").isEmpty ? "L’ordinateur qui héberge a perdu son réseau. Tes messages partiront à son retour."
                : e.bool("moved") ? "L’ordinateur a changé de réseau : son adresse a changé. Demande une nouvelle invitation si la connexion ne revient pas."
                : "Réseau retrouvé."
        case "sync": if let d = e.map("d") { absorb(d) }
        case "down": online = false; present = []
        case "online": present = Set(e.ids("ids"))
        case "typing":
            let c = e.int("conv"), u = e.int("user")
            typing[c, default: []].insert(u)
            DispatchQueue.main.asyncAfter(deadline: .now() + 5) { [weak self] in self?.typing[c]?.remove(u) } // comme la page web.
        case "bye":
            stop(); keep.token = nil
            signedOut = e.str("why") == "removed" ? "Ton compte a été retiré de ce groupe." : "Ta session a expiré sur cet appareil. Demande une nouvelle invitation."
        default: break
        }
    }

    private func absorb(_ d: JSON) {
        if d.bool("fresh") { msgs = [:]; statuses = [:] }
        hidden = d.bool("hidden"); blocked = d.ids("blocked")
        told(d.list("status") as? [JSON])
        for u in d.list("users") as? [JSON] ?? [] { let p = parseUser(u); users[p.id] = p }
        for c in d.list("convs") as? [JSON] ?? [] { let p = parseConv(c); convs[p.id] = p }
        let ids = Set(d.ids("ids"))
        for gone in convs.keys where !ids.contains(gone) { convs[gone] = nil; msgs = msgs.filter { $0.value.conv != gone } }
        for raw in d.list("msgs") as? [JSON] ?? [] {
            let m = parseMsg(raw); msgs[m.id] = m
            typing[m.conv]?.remove(m.from)
            if m.from == me, let cid = raw["cid"] as? String { queue.removeAll { $0.cid == cid } }
        }
        if d["saved"] != nil { saved = d.ids("saved") }
    }

    /// Version lisible d'un message ; dans une conversation secrète, déchiffrée sur l'iPhone.
    func view(_ m: Msg) -> Msg {
        guard let c = convs[m.conv], c.secret, !m.del, m.text.hasPrefix("e1.") else { return m }
        if case let (rev, v)? = clear[m.id], rev == m.rev { return v }
        var v = m
        if let e = try? Secret.open(c, me, m.text) {
            v.kind = e.str("k") == "code" ? "code" : m.kind == "file" ? "file" : "text"
            v.text = e.str("t")
            v.meta = ["lang": e.str("l"), "voice": e.int("v"), "ms": e.int("ms")]
            if var f = m.file { f.name = e["n"] as? String ?? "fichier"; f.mime = e.str("m"); f.size = e["s"] != nil ? e.int("s") : f.size; f.nonce = e["x"] as? String; v.file = f }
        } else { v.kind = "text"; v.text = "🔒 Illisible sur cet appareil : la clé de cette conversation n’y est pas."; v.locked = true }
        clear[m.id] = (m.rev, v)
        return v
    }
    func preview(_ raw: Msg) -> String {
        let v = view(raw)
        if v.del { return "Message supprimé" }
        switch v.kind {
        case "file": return v.meta.int("voice") == 1 ? "Message vocal" : v.file?.mime.hasPrefix("image/") == true ? "Photo" : v.file?.name ?? "Fichier"
        case "code": return "Extrait de code"
        case "poll": return "Sondage : " + v.text
        case "share": return "Application partagée : " + v.text
        case "call": return "Appel"
        default: return v.text.replacingOccurrences(of: #"\*\*|__|~~|`|\|\|"#, with: "", options: .regularExpression)
        }
    }

    /// État d'une conversation secrète vu de cet appareil.
    func secretState(_ c: Conv) -> String {
        let mine = c.members.first { $0.id == me }, o = c.members.first { $0.id != me }
        if mine?.key == nil { return "invite" }
        if mine?.dev != device || !Secret.hasKey(mine?.key) { return "elsewhere" }
        return o?.key == nil ? "wait" : "ok"
    }

    func ask(_ op: String, _ body: JSON = [:], _ done: @escaping (JSON) -> Void = { _ in }) {
        guard let link else { return done(["err": "Pas de connexion."]) }
        link.ask(op, body, done)
    }

    private func call(_ e: JSON) {
        let who = (e.list("peers") as? [JSON] ?? []).map { $0.int("user") }
        calls[e.int("conv")] = who.isEmpty ? nil : Call(conv: e.int("conv"), peers: who)
    }
    private func told(_ list: [JSON]?) {
        for s in list ?? [] {
            let id = s.int("id")
            if s.bool("del") { statuses[id] = nil; continue }
            let views = (s["views"] as? [JSON]).map { $0.map { ($0.int("user"), $0.int("at")) } }
            statuses[id] = Status(id: id, user: s.int("user"), color: Int(s.int("color")), at: s.int("at"), until: Date().addingTimeInterval(Double(s.int("left")) / 1000),
                                  text: s.str("text"), file: s.map("file").map { FileRef(id: $0.int("id"), name: "statut", mime: $0.str("mime"), size: $0.int("size")) },
                                  seen: s.bool("seen"), except: Int(s.int("except")), views: views)
        }
    }
    func statusOf(_ user: Int64) -> [Status] { statuses.values.filter { $0.user == user && $0.until > Date() }.sorted { $0.id < $1.id } }
    /// Ordre des statuts des autres : ceux pas encore vus d'abord, puis les plus récents.
    func stories() -> [Int64] {
        Array(Set(statuses.values.map(\.user))).filter { $0 != me && !user($0).gone && !statusOf($0).isEmpty }.sorted { a, b in
            let fa = statusOf(a).contains { !$0.seen }, fb = statusOf(b).contains { !$0.seen }
            return fa != fb ? fa : (statusOf(a).last?.id ?? 0) > (statusOf(b).last?.id ?? 0)
        }
    }
    func seeStatus(_ s: Status) { guard s.user != me, !s.seen else { return }; statuses[s.id]?.seen = true; ask("status.view", ["status": s.id]) }
    func replyStatus(_ s: Status, _ text: String) {
        ask("direct", ["user": s.user]) { [weak self] r in
            guard let self, r["conv"] != nil else { return }
            self.queue.append(Pending(cid: uid(), conv: r.int("conv"), kind: "text", text: text, reply: 0, meta: ["status": s.text.isEmpty ? "Photo" : String(s.text.prefix(60))]))
            self.flush(); self.note = "Réponse envoyée à \(self.user(s.user).name)"
        }
    }
    /// Publie un statut ; même identifiant à chaque essai, une coupure ne publie jamais deux fois.
    func postStatus(cid: String, text: String, color: Int, photo: Data?, except: [Int64]) async -> String? {
        guard let link else { return "Pas de connexion." }
        var file: Int64 = 0
        do {
            if let photo {
                let d: JSON = await withCheckedContinuation { k in ask("file", ["conv": 0, "name": "statut", "mime": "image/jpeg", "size": photo.count]) { k.resume(returning: $0) } }
                if let e = d["err"] as? String { return e }
                file = d.int("file"); try await link.upload(file, photo, token: keep.token)
            }
        } catch { return error.localizedDescription }
        let r: JSON = await withCheckedContinuation { k in ask("status.post", ["cid": cid, "text": text, "color": color, "file": file, "except": except]) { k.resume(returning: $0) } }
        return r.bool("cut") ? "Pas de connexion. Réessaie au retour du réseau." : r["err"] as? String
    }
    func allMsgs(_ kind: String) -> [Msg] { msgs.values.filter { $0.kind == kind }.sorted { $0.id > $1.id } }

    func send(_ conv: Int64, _ text: String, reply: Int64 = 0) {
        guard let c = convs[conv] else { return }
        let t = text.trimmingCharacters(in: .whitespacesAndNewlines)
        var kind = "text", body = t, lang = ""
        if let r = try? NSRegularExpression(pattern: #"^```(\w*)\n?([\s\S]*?)\n?```$"#).firstMatch(in: t, range: NSRange(t.startIndex..., in: t)),
           let l = Range(r.range(at: 1), in: t), let b = Range(r.range(at: 2), in: t) { kind = "code"; lang = String(t[l]); body = String(t[b]) }
        if c.secret {
            guard let sealed = try? Secret.seal(c, me, ["k": kind, "t": body, "l": lang]) else { return }
            queue.append(Pending(cid: uid(), conv: conv, kind: "text", text: sealed, reply: reply, meta: nil, sealed: true))
        } else {
            queue.append(Pending(cid: uid(), conv: conv, kind: kind, text: body, reply: reply, meta: lang.isEmpty ? nil : ["lang": lang]))
        }
        flush()
    }
    func poll(_ conv: Int64, _ question: String, _ options: [String], multi: Bool) {
        queue.append(Pending(cid: uid(), conv: conv, kind: "poll", text: question, reply: 0, meta: ["opts": options, "multi": multi])); flush()
    }
    func flush() {
        for q in queue where q.err == nil && !flying.contains(q.cid) {
            if flying.count >= 16 { break }
            flying.insert(q.cid)
            var body: JSON = ["conv": q.conv, "cid": q.cid, "kind": q.kind, "text": q.text]
            if q.reply != 0 { body["reply"] = q.reply }
            if let m = q.meta { body["meta"] = m }
            ask("post", body) { [weak self] r in
                guard let self else { return }
                self.flying.remove(q.cid)
                if r.bool("cut") { return }
                if let err = r["err"] as? String { if let i = self.queue.firstIndex(where: { $0.cid == q.cid }) { self.queue[i].err = err } }
                else { self.queue.removeAll { $0.cid == q.cid } }
                self.flush()
            }
        }
    }

    func markRead(_ conv: Int64) {
        guard let c = convs[conv], c.unread > 0, let last = thread(conv).last else { return }
        ask("read", ["conv": conv, "upto": last.id])
    }
    func react(_ m: Msg, _ emoji: String) { ask("react", ["msg": m.id, "emoji": emoji, "on": !(m.react[emoji]?.contains(me) ?? false)]) }
    func vote(_ m: Msg, _ i: Int) {
        let mine = Set(m.votes.filter { $0.value.contains(me) }.keys)
        let picked: Set<Int> = m.meta.bool("multi") ? (mine.contains(i) ? mine.subtracting([i]) : mine.union([i])) : (mine.contains(i) ? [] : [i])
        ask("vote", ["msg": m.id, "opts": Array(picked)])
    }
    func openSecret(_ user: Int64, _ done: @escaping (Int64?) -> Void) {
        guard let pub = try? Secret.newKey() else { return done(nil) }
        ask("secret", ["user": user, "key": pub]) { r in done(r["conv"] != nil ? r.int("conv") : nil) }
    }
    func acceptSecret(_ c: Conv) { if let pub = try? Secret.newKey() { ask("secret.accept", ["conv": c.id, "key": pub]) } }

    /// Fichier : chiffré d'abord dans une conversation secrète, puis envoyé par morceaux.
    func attach(_ conv: Int64, name: String, mime: String, data: Data) async -> String? {
        guard let c = convs[conv], let link else { return "Pas de connexion." }
        var bytes = data, text = "", fname = name, fmime = mime
        do {
            if c.secret {
                if data.count > 200_000_000 { return "Une conversation secrète accepte 200 Mo par fichier." }
                let (sealed, nonce) = try Secret.sealFile(c, me, data)
                text = try Secret.seal(c, me, ["k": "file", "t": "", "n": name, "m": mime, "s": data.count, "x": nonce])
                bytes = sealed; fname = "secret"; fmime = "application/octet-stream"
            }
            let d: JSON = await withCheckedContinuation { k in ask("file", ["conv": conv, "name": fname, "mime": fmime, "size": bytes.count]) { k.resume(returning: $0) } }
            if let e = d["err"] as? String { return e }
            try await link.upload(d.int("file"), bytes, token: keep.token)
            let r: JSON = await withCheckedContinuation { k in ask("post", ["conv": conv, "cid": uid(), "kind": "file", "file": d.int("file"), "text": text]) { k.resume(returning: $0) } }
            return r["err"] as? String
        } catch { return error.localizedDescription }
    }
    /// Contenu lisible d'un fichier, déchiffré s'il vient d'une conversation secrète.
    func fetch(_ m: Msg) async throws -> Data {
        guard let link, let f = m.file else { throw NSError(domain: "devsky", code: 1) }
        let raw = try await link.download(f.id, token: keep.token)
        if let c = convs[m.conv], c.secret, let nonce = f.nonce { return try Secret.openFile(c, me, raw, nonce) }
        return raw
    }

    func logout() {
        if let t = keep.token { ask("logout", ["token": t]) }
        stop(); keep.forget(); signedOut = "Tu es déconnecté."
    }
}
