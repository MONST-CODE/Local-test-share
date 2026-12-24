// DEVSKY — Secret.swift — conversations secrètes, compatibles octet pour octet
// avec web/secret.js et l'application Android (Secret.kt) :
//
//   ECDH P-256 -> HKDF-SHA-256 (sel « devsky secret <id> », info = clés publiques
//   brutes en base64, triées, jointes par « | ») -> AES-256-GCM.
//   Texte : « e1. » + base64(iv 12 | chiffré | étiquette 16), données associées « devsky/<id>/m ».
//   Fichiers : morceaux de 64 Kio ; le nonce de départ voit ses octets 8 à 11 (grand-boutiste)
//   combinés par XOR au numéro du morceau ; données associées « …/f<i>/<total> ».
//
// La clé privée naît dans la Secure Enclave quand l'appareil en a une : elle ne peut
// pas en sortir, même pour l'application. Tout vient de CryptoKit.
import CryptoKit
import Foundation

enum Secret {
    static let part = 65536
    static let emo = ["🐶", "🐱", "🦁", "🐯", "🦊", "🐻", "🐼", "🐨", "🐸", "🐵", "🦉", "🐧", "🐢", "🐙", "🦋", "🐝", "🌵", "🌻", "🍀", "🍁", "🍄", "🌍", "🌙", "⭐", "🔥", "🌈", "⚡", "💧", "🍎", "🍋", "🍇", "🍉", "🥥", "🥑", "🌽", "🍞", "🧀", "🍕", "⚽", "🏀", "🎲", "🎸", "🎺", "🚗", "🚲", "🚀", "⛵", "🏠", "⏰", "💡", "🔑", "📌", "🎁", "🎈", "📷", "🔔", "💎", "👑", "🧭", "🧩", "🎯", "🐳", "🦒", "🍒"]
    private static var cache: [String: SymmetricKey] = [:]

    /// Nouvelle paire pour une conversation : la clé publique part au nœud, la privée reste ici.
    static func newKey() throws -> String {
        if SecureEnclave.isAvailable {
            let k = try SecureEnclave.P256.KeyAgreement.PrivateKey()
            let pub = k.publicKey.x963Representation.base64EncodedString()
            Keychain.set("se:" + pub, k.dataRepresentation) // jeton chiffré, utilisable sur cet appareil seulement.
            return pub
        }
        let k = P256.KeyAgreement.PrivateKey()
        let pub = k.publicKey.x963Representation.base64EncodedString()
        Keychain.set("sk:" + pub, k.rawRepresentation)
        return pub
    }
    static func hasKey(_ pub: String?) -> Bool { pub.map { Keychain.get("se:" + $0) != nil || Keychain.get("sk:" + $0) != nil } ?? false }

    private static func agree(_ own: String, _ other: P256.KeyAgreement.PublicKey) throws -> SharedSecret {
        if let d = Keychain.get("se:" + own) { return try SecureEnclave.P256.KeyAgreement.PrivateKey(dataRepresentation: d).sharedSecretFromKeyAgreement(with: other) }
        if let d = Keychain.get("sk:" + own) { return try P256.KeyAgreement.PrivateKey(rawRepresentation: d).sharedSecretFromKeyAgreement(with: other) }
        throw NSError(domain: "devsky", code: 2, userInfo: [NSLocalizedDescriptionKey: "Clé absente de cet appareil."])
    }
    static func key(_ c: Conv, _ me: Int64) throws -> SymmetricKey {
        guard let a = c.members.first(where: { $0.id == me })?.key, let b = c.members.first(where: { $0.id != me })?.key,
              let raw = Data(base64Encoded: b) else { throw NSError(domain: "devsky", code: 3, userInfo: [NSLocalizedDescriptionKey: "Clé manquante."]) }
        let id = "\(c.id)\(a)\(b)"
        if let k = cache[id] { return k }
        let shared = try agree(a, try P256.KeyAgreement.PublicKey(x963Representation: raw))
        let k = shared.hkdfDerivedSymmetricKey(using: SHA256.self, salt: Data("devsky secret \(c.id)".utf8),
                                               sharedInfo: Data([a, b].sorted().joined(separator: "|").utf8), outputByteCount: 32)
        cache[id] = k
        return k
    }
    private static func aad(_ c: Conv, _ x: String) -> Data { Data("devsky/\(c.id)/\(x)".utf8) }

    static func seal(_ c: Conv, _ me: Int64, _ obj: JSON) throws -> String {
        let box = try AES.GCM.seal(dump(obj), using: try key(c, me), nonce: AES.GCM.Nonce(), authenticating: aad(c, "m"))
        return "e1." + box.combined!.base64EncodedString()
    }
    static func open(_ c: Conv, _ me: Int64, _ text: String) throws -> JSON {
        guard text.hasPrefix("e1."), let raw = Data(base64Encoded: String(text.dropFirst(3))) else { throw NSError(domain: "devsky", code: 4) }
        let plain = try AES.GCM.open(try AES.GCM.SealedBox(combined: raw), using: try key(c, me), authenticating: aad(c, "m"))
        guard let j = parse(plain) else { throw NSError(domain: "devsky", code: 5) }
        return j
    }

    private static func nonce(_ start: Data, _ i: Int) throws -> AES.GCM.Nonce {
        var n = [UInt8](start)
        let v = UInt32(i)
        for k in 0..<4 { n[8 + k] ^= UInt8((v >> (24 - 8 * UInt32(k))) & 0xff) }
        return try AES.GCM.Nonce(data: n)
    }
    static func sealFile(_ c: Conv, _ me: Int64, _ data: Data) throws -> (Data, String) {
        let k = try key(c, me), start = Data((0..<12).map { _ in UInt8.random(in: 0...255) })
        let total = max(1, (data.count + part - 1) / part)
        var out = Data(capacity: data.count + 16 * total)
        for i in 0..<total {
            let lo = data.startIndex + i * part, hi = min(lo + part, data.endIndex)
            let box = try AES.GCM.seal(data[lo..<hi], using: k, nonce: try nonce(start, i), authenticating: aad(c, "f\(i)/\(total)"))
            out.append(box.ciphertext); out.append(box.tag)
        }
        return (out, start.base64EncodedString())
    }
    static func openFile(_ c: Conv, _ me: Int64, _ data: Data, _ start: String) throws -> Data {
        guard let s = Data(base64Encoded: start) else { throw NSError(domain: "devsky", code: 6) }
        let k = try key(c, me), step = part + 16, total = max(1, (data.count + step - 1) / step)
        var out = Data(capacity: data.count)
        for i in 0..<total {
            let lo = data.startIndex + i * step, hi = min(lo + step, data.endIndex)
            guard hi - lo >= 16 else { throw NSError(domain: "devsky", code: 7) }
            let box = try AES.GCM.SealedBox(nonce: try nonce(s, i), ciphertext: data[lo..<hi - 16], tag: data[hi - 16..<hi])
            out.append(try AES.GCM.open(box, using: k, authenticating: aad(c, "f\(i)/\(total)")))
        }
        return out
    }

    /// Même empreinte sur les deux appareils = aucune clé substituée en chemin.
    static func print(_ c: Conv) -> (String, String) {
        let h = Array(SHA256.hash(data: Data(c.members.compactMap(\.key).sorted().joined(separator: "|").utf8)))
        let code = hex(h[8..<24]); var groups: [String] = []
        var i = code.startIndex
        while i < code.endIndex { let j = code.index(i, offsetBy: 4); groups.append(String(code[i..<j])); i = j }
        return (h[0..<8].map { emo[Int($0) % 64] }.joined(separator: " "), groups.joined(separator: " "))
    }
}
