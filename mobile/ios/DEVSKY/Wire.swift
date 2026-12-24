// DEVSKY — Wire.swift — liaison avec le nœud : TLS épinglé, entrée, WebSocket, fichiers.
//
// Le nœud crée son propre certificat. L'application relève son empreinte SHA-256,
// la personne la compare à celle affichée sous le code QR, puis l'application ne
// fait plus confiance qu'à ce certificat-là, à l'octet près.
import CryptoKit
import Foundation
import Security
import UIKit

typealias JSON = [String: Any]

func hex(_ d: some Sequence<UInt8>) -> String { d.map { String(format: "%02x", $0) }.joined() }
func sha256hex(_ d: Data) -> String { hex(SHA256.hash(data: d)) }
func parse(_ d: Data) -> JSON? { (try? JSONSerialization.jsonObject(with: d)) as? JSON }
func dump(_ j: JSON) -> Data { (try? JSONSerialization.data(withJSONObject: j)) ?? Data("{}".utf8) }
extension Dictionary where Key == String, Value == Any {
    func int(_ k: String) -> Int64 { (self[k] as? NSNumber)?.int64Value ?? 0 }
    func str(_ k: String) -> String { self[k] as? String ?? "" }
    func bool(_ k: String) -> Bool { (self[k] as? NSNumber)?.boolValue ?? false }
    func map(_ k: String) -> JSON? { self[k] as? JSON }
    func list(_ k: String) -> [Any] { self[k] as? [Any] ?? [] }
    func ids(_ k: String) -> [Int64] { list(k).compactMap { ($0 as? NSNumber)?.int64Value } }
}

/// Lien d'invitation : https://192.168.1.20:23701/#i=K7QF-2MXA-9TRD-4BCS
struct Invite: Equatable { let origin: String; let code: String }
func parseInvite(_ text: String) -> Invite? {
    let re = try! NSRegularExpression(pattern: #"(https://[0-9A-Za-z.\-\[\]:]+)/?#i=([0-9A-Za-z\-]{16,24})"#)
    let s = text.trimmingCharacters(in: .whitespacesAndNewlines)
    guard let m = re.firstMatch(in: s, range: NSRange(s.startIndex..., in: s)),
          let o = Range(m.range(at: 1), in: s), let c = Range(m.range(at: 2), in: s) else { return nil }
    return Invite(origin: String(s[o]), code: String(s[c]))
}

/// N'accepte qu'un certificat, désigné par son empreinte. `expected` nil : relève l'empreinte et refuse.
final class Pin: NSObject, URLSessionDelegate, URLSessionTaskDelegate {
    let expected: String?
    private(set) var seen: String?
    init(_ expected: String?) { self.expected = expected }
    func urlSession(_ session: URLSession, didReceive challenge: URLAuthenticationChallenge,
                    completionHandler: @escaping (URLSession.AuthChallengeDisposition, URLCredential?) -> Void) {
        guard challenge.protectionSpace.authenticationMethod == NSURLAuthenticationMethodServerTrust,
              let trust = challenge.protectionSpace.serverTrust,
              let leaf = (SecTrustCopyCertificateChain(trust) as? [SecCertificate])?.first else { return completionHandler(.cancelAuthenticationChallenge, nil) }
        let print = sha256hex(SecCertificateCopyData(leaf) as Data)
        seen = print
        if let expected, print == expected { completionHandler(.useCredential, URLCredential(trust: trust)) }
        else { completionHandler(.cancelAuthenticationChallenge, nil) }
    }
}
func session(_ pin: Pin) -> URLSession {
    let c = URLSessionConfiguration.ephemeral
    c.timeoutIntervalForRequest = 60; c.waitsForConnectivity = false
    // Le nœud nomme l'appareil d'après ce nom : « Application sur iPhone ».
    c.httpAdditionalHeaders = ["User-Agent": UIDevice.current.userInterfaceIdiom == .pad ? "DEVSKY iPad" : "DEVSKY iPhone"]
    return URLSession(configuration: c, delegate: pin, delegateQueue: nil)
}

/// Relève l'empreinte du certificat : rien d'autre que la poignée de main TLS ne part.
func probe(_ origin: String) async -> String? {
    let pin = Pin(nil)
    var req = URLRequest(url: URL(string: origin + "/")!); req.httpMethod = "HEAD"; req.timeoutInterval = 10
    _ = try? await session(pin).data(for: req)
    return pin.seen
}
func postJSON(_ s: URLSession, _ origin: String, _ path: String, _ body: JSON) async -> JSON {
    var req = URLRequest(url: URL(string: origin + path)!)
    req.httpMethod = "POST"; req.setValue(origin, forHTTPHeaderField: "Origin"); req.setValue("application/json", forHTTPHeaderField: "Content-Type")
    req.httpBody = dump(body)
    guard let (d, _) = try? await s.data(for: req) else { return ["err": "Pas de connexion. Vérifie que tu es sur le même Wi-Fi.", "cut": true] }
    return parse(d) ?? ["err": "Réponse illisible."]
}

/// Trousseau iOS : le jeton de session n'est jamais écrit en clair, ni sauvegardé ailleurs.
enum Keychain {
    static func set(_ name: String, _ value: Data?) {
        let q: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: "devsky", kSecAttrAccount as String: name]
        SecItemDelete(q as CFDictionary)
        guard let value else { return }
        var add = q; add[kSecValueData as String] = value; add[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
        SecItemAdd(add as CFDictionary, nil)
    }
    static func get(_ name: String) -> Data? {
        let q: [String: Any] = [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: "devsky", kSecAttrAccount as String: name, kSecReturnData as String: true]
        var out: CFTypeRef?
        return SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess ? out as? Data : nil
    }
    static func wipe() { SecItemDelete([kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: "devsky"] as CFDictionary) }
}

struct Keep {
    var origin: String? { get { UserDefaults.standard.string(forKey: "origin") } nonmutating set { UserDefaults.standard.set(newValue, forKey: "origin") } }
    var pin: String? { get { UserDefaults.standard.string(forKey: "pin") } nonmutating set { UserDefaults.standard.set(newValue, forKey: "pin") } }
    var token: String? {
        get { Keychain.get("token").flatMap { String(data: $0, encoding: .utf8) } }
        nonmutating set { Keychain.set("token", newValue.map { Data($0.utf8) }) }
    }
    func forget() { origin = nil; pin = nil; Keychain.wipe() }
}

/// Liaison temps réel : réponses par identifiant, événements sur le fil principal,
/// reconnexion automatique avec une attente croissante et un peu de hasard.
@MainActor
final class Link {
    let origin: String
    let http: URLSession
    private let token: () -> String?
    private let onEvent: (JSON) -> Void
    private var ws: URLSessionWebSocketTask?
    private var n: Int64 = 1
    private var wait: [Int64: (JSON) -> Void] = [:]
    private var delay: Double = 0.5
    private var closed = false
    var rev: Int64 = 0
    private(set) var up = false

    init(origin: String, pin: String, token: @escaping () -> String?, onEvent: @escaping (JSON) -> Void) {
        self.origin = origin; self.http = session(Pin(pin)); self.token = token; self.onEvent = onEvent
    }

    func open() {
        guard ws == nil, !closed, let t = token() else { return }
        var req = URLRequest(url: URL(string: origin.replacingOccurrences(of: "https", with: "wss") + "/ws")!)
        req.setValue(origin, forHTTPHeaderField: "Origin")
        let socket = http.webSocketTask(with: req)
        ws = socket
        socket.resume()
        socket.send(.string(String(data: dump(["token": t, "since": rev]), encoding: .utf8)!)) { [weak self] e in if e != nil { Task { @MainActor in self?.lost(socket) } } }
        listen(socket)
        ping(socket)
    }
    private func listen(_ socket: URLSessionWebSocketTask) {
        socket.receive { [weak self] result in
            Task { @MainActor in
                guard let self, socket === self.ws else { return }
                switch result {
                case .failure: self.lost(socket)
                case .success(let m):
                    if case .string(let s) = m, let j = parse(Data(s.utf8)) {
                        if let re = (j["re"] as? NSNumber)?.int64Value { self.wait.removeValue(forKey: re)?(j) }
                        else {
                            if let d = j.map("d") { self.rev = d.int("rev") }
                            if j.str("t") == "hello" { self.up = true; self.delay = 0.5 }
                            self.onEvent(j)
                        }
                    }
                    self.listen(socket)
                }
            }
        }
    }
    private func ping(_ socket: URLSessionWebSocketTask) {
        DispatchQueue.main.asyncAfter(deadline: .now() + 25) { [weak self] in
            guard let self, socket === self.ws else { return }
            socket.sendPing { e in if e != nil { Task { @MainActor in self.lost(socket) } } }
            self.ping(socket)
        }
    }
    private func lost(_ socket: URLSessionWebSocketTask) {
        guard socket === ws else { return }
        socket.cancel(with: .goingAway, reason: nil)
        ws = nil; let was = up; up = false
        let pending = wait.values; wait.removeAll()
        pending.forEach { $0(["err": "Connexion coupée.", "cut": true]) }
        if was { onEvent(["t": "down"]) }
        if closed { return }
        let d = delay * Double.random(in: 0.7...1.3); delay = min(delay * 1.7, 15)
        DispatchQueue.main.asyncAfter(deadline: .now() + d) { [weak self] in self?.open() }
    }
    func retry() { delay = 0.5; open() }
    func close() { closed = true; ws?.cancel(with: .normalClosure, reason: nil); ws = nil; up = false }

    func ask(_ op: String, _ body: JSON = [:], _ done: @escaping (JSON) -> Void = { _ in }) {
        guard up, let socket = ws else { return done(["err": "Pas de connexion.", "cut": true]) }
        let id = n; n += 1
        wait[id] = done
        var b = body; b["id"] = id; b["op"] = op
        socket.send(.string(String(data: dump(b), encoding: .utf8)!)) { _ in }
        DispatchQueue.main.asyncAfter(deadline: .now() + 20) { [weak self] in
            guard let self, let f = self.wait.removeValue(forKey: id) else { return }
            f(["err": "Pas de réponse.", "cut": true]); self.ws.map { self.lost($0) }
        }
    }

    /// Fichier : envoyé par morceaux, repris là où le réseau l'a coupé.
    nonisolated func upload(_ id: Int64, _ data: Data, token: String?) async throws {
        var at = 0, fails = 0
        while at < data.count {
            let part = min(data.count - at, 512 * 1024)
            var req = URLRequest(url: URL(string: "\(origin)/api/file/\(id)?at=\(at)")!)
            req.httpMethod = "PUT"; req.setValue("Bearer \(token ?? "")", forHTTPHeaderField: "Authorization"); req.setValue(origin, forHTTPHeaderField: "Origin")
            do {
                let (d, r) = try await http.upload(for: req, from: data.subdata(in: at..<at + part))
                let code = (r as? HTTPURLResponse)?.statusCode ?? 0, j = parse(d) ?? [:]
                if code == 409, j["have"] != nil { at = Int(j.int("have")); if j.bool("done") { break }; continue }
                guard code == 200 else { throw NSError(domain: "devsky", code: code, userInfo: [NSLocalizedDescriptionKey: j["err"] as? String ?? "Envoi refusé."]) }
                at = Int(j.int("have")); fails = 0
            } catch let e as NSError where e.domain == "devsky" { throw e } catch {
                fails += 1
                if fails > 30 { throw NSError(domain: "devsky", code: 0, userInfo: [NSLocalizedDescriptionKey: "Le réseau ne tient pas. Réessaie plus tard."]) }
                try await Task.sleep(nanoseconds: UInt64(min(500 * fails, 5000)) * 1_000_000)
            }
        }
    }
    nonisolated func download(_ id: Int64, token: String?) async throws -> Data {
        var req = URLRequest(url: URL(string: "\(origin)/api/file/\(id)")!)
        req.setValue("Bearer \(token ?? "")", forHTTPHeaderField: "Authorization")
        let (d, r) = try await http.data(for: req)
        guard (r as? HTTPURLResponse)?.statusCode == 200 else { throw NSError(domain: "devsky", code: 1, userInfo: [NSLocalizedDescriptionKey: "Fichier indisponible."]) }
        return d
    }
}
