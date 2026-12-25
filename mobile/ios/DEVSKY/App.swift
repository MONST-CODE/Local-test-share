// DEVSKY — App.swift — l'application iPhone : entrée, liste, conversation.
// Mêmes règles que la page web et l'application Android : aucun mot technique,
// une action principale par écran, thème clair et sombre suivant le téléphone.
import SwiftUI
import UniformTypeIdentifiers
import VisionKit

let brand = Color(red: 0.59, green: 0.35, blue: 0.21)
let palette: [Color] = [0xC2185B, 0x7B1FA2, 0x303F9F, 0x0288D1, 0x00796B, 0x689F38, 0xF57C00, 0x5D4037].map {
    Color(red: Double(($0 >> 16) & 255) / 255, green: Double(($0 >> 8) & 255) / 255, blue: Double($0 & 255) / 255)
}
func hour(_ ms: Int64) -> String { Date(timeIntervalSince1970: Double(ms) / 1000).formatted(date: .omitted, time: .shortened) }

@main
struct DEVSKYApp: App {
    @StateObject private var hub = Hub()
    @Environment(\.scenePhase) private var phase
    var body: some Scene {
        WindowGroup {
            Root().environmentObject(hub).tint(brand)
                .onChange(of: phase) { p in
                    // Pas de liaison permanente en arrière-plan : la batterie d'abord.
                    if p == .active, hub.keep.token != nil { hub.start() } else if p == .background { hub.stop() }
                }
        }
    }
}

struct Root: View {
    @EnvironmentObject var hub: Hub
    @State private var signed = Keep().token != nil
    var body: some View {
        Group { if signed { MainTabs() } else { Join { signed = true; hub.signedOut = nil; hub.start() } } }
            .onChange(of: hub.signedOut) { if $0 != nil { signed = false } }
    }
}

/// Comme la page web : « Messages » et « Code », puis les Paramètres.
struct MainTabs: View {
    @EnvironmentObject var hub: Hub
    @State private var tab = 0
    @State private var path: [Int64] = []
    var body: some View {
        let unread = hub.convs.values.reduce(0) { $0 + ($1.muted ? 0 : Int($1.unread)) }
        TabView(selection: $tab) {
            Chats(path: $path).tabItem { Label("Messages", systemImage: "bubble.left.and.bubble.right") }.tag(0).badge(unread)
            CodeView { id in path = [id]; tab = 0 }.tabItem { Label("Code", systemImage: "chevron.left.forwardslash.chevron.right") }.tag(1)
            SettingsView().tabItem { Label("Paramètres", systemImage: "gearshape") }.tag(2)
        }
        .overlay(alignment: .top) {
            if let n = hub.note {
                Text(n).font(.footnote).padding(12).background(.regularMaterial, in: RoundedRectangle(cornerRadius: 12)).padding(.top, 8).padding(.horizontal)
                    .onTapGesture { hub.note = nil }
                    .task(id: n) { try? await Task.sleep(nanoseconds: 3_500_000_000); if hub.note == n { hub.note = nil } }
                    .accessibilityAddTraits(.updatesFrequently)
            }
        }
    }
}

// ---- entrée : code QR ou lien, empreinte vérifiée, prénom ----------------------------
struct Scanner: UIViewControllerRepresentable {
    let found: (String) -> Void
    func makeUIViewController(context: Context) -> DataScannerViewController {
        let v = DataScannerViewController(recognizedDataTypes: [.barcode(symbologies: [.qr])], isHighlightingEnabled: true)
        v.delegate = context.coordinator; try? v.startScanning(); return v
    }
    func updateUIViewController(_ v: DataScannerViewController, context: Context) {}
    func makeCoordinator() -> Coordinator { Coordinator(found) }
    final class Coordinator: NSObject, DataScannerViewControllerDelegate {
        let found: (String) -> Void
        init(_ f: @escaping (String) -> Void) { found = f }
        func dataScanner(_ s: DataScannerViewController, didAdd items: [RecognizedItem], allItems: [RecognizedItem]) {
            for case .barcode(let b) in items { if let v = b.payloadStringValue { s.stopScanning(); found(v); return } }
        }
    }
}

struct Join: View {
    @EnvironmentObject var hub: Hub
    let done: () -> Void
    @State private var invite: Invite?
    @State private var print: String?
    @State private var trusted = false
    @State private var needName = false
    @State private var name = ""
    @State private var pasted = ""
    @State private var err: String?
    @State private var busy = false
    @State private var scanning = false

    func enter(_ withName: Bool) {
        guard let i = invite, let p = print else { return }
        busy = true; err = nil
        Task {
            var body: JSON = ["code": i.code]; if withName { body["name"] = name }
            let r = await postJSON(session(Pin(p)), i.origin, "/api/join", body)
            busy = false
            if let t = r["token"] as? String { hub.keep.origin = i.origin; hub.keep.pin = p; hub.keep.token = t; done() }
            else if r.str("need") == "name" { needName = true }
            else { err = r["err"] as? String ?? "Réessaie." }
        }
    }
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                Text("DEVSKY").font(.title2.bold()).foregroundStyle(brand)
                if invite == nil {
                    Text("Rejoins ton groupe").font(.largeTitle.bold())
                    Text("Scanne le code QR affiché sur l’ordinateur qui héberge, ou colle le lien d’invitation. Ton iPhone doit être sur le même Wi-Fi.")
                    if DataScannerViewController.isSupported {
                        Button { scanning = true } label: { Label("Scanner le code QR", systemImage: "qrcode.viewfinder").frame(maxWidth: .infinity, minHeight: 44) }.buttonStyle(.borderedProminent)
                    }
                    TextField("Ou colle le lien", text: $pasted).textFieldStyle(.roundedBorder).textInputAutocapitalization(.never).autocorrectionDisabled()
                    Button("Continuer") { invite = parseInvite(pasted); if invite == nil { err = "Ce lien n’est pas une invitation DEVSKY." } }.buttonStyle(.bordered)
                } else if print == nil {
                    if busy { ProgressView("Recherche de l’ordinateur…") } else { Button("Recommencer") { invite = nil; err = nil } }
                } else if !trusted {
                    Text("Vérifie l’ordinateur").font(.largeTitle.bold())
                    Text("Compare ces caractères avec l’« empreinte du certificat » affichée sous le code QR. S’ils sont identiques, personne ne s’est glissé entre ton iPhone et l’ordinateur.")
                    Text(stride(from: 0, to: print!.count, by: 4).map { i in String(print!.dropFirst(i).prefix(4)) }.joined(separator: " "))
                        .font(.system(.body, design: .monospaced)).padding().background(brand.opacity(0.12), in: RoundedRectangle(cornerRadius: 12))
                    Button { trusted = true; enter(false) } label: { Text("C’est la même").frame(maxWidth: .infinity, minHeight: 44) }.buttonStyle(.borderedProminent)
                    Button("Elle est différente", role: .destructive) { invite = nil; print = nil; err = "Empreinte différente : n’entre pas. Demande une nouvelle invitation." }
                } else if needName {
                    Text("Bienvenue").font(.largeTitle.bold())
                    Text("Choisis le nom que les autres verront. Pas de numéro ni de mot de passe.")
                    TextField("Ton prénom ou ton surnom", text: $name).textFieldStyle(.roundedBorder).onChange(of: name) { if $0.count > 48 { name = String($0.prefix(48)) } }
                    Button { enter(true) } label: { Text("Continuer").frame(maxWidth: .infinity, minHeight: 44) }.buttonStyle(.borderedProminent)
                        .disabled(name.trimmingCharacters(in: .whitespaces).isEmpty || busy)
                } else { ProgressView() }
                if let e = err ?? hub.signedOut { Text(e).foregroundStyle(.red) }
            }.padding(24)
        }
        .sheet(isPresented: $scanning) {
            Scanner { v in scanning = false; invite = parseInvite(v); if invite == nil { err = "Ce code QR n’est pas une invitation DEVSKY." } }.ignoresSafeArea()
        }
        .task(id: invite) {
            guard let i = invite else { return }
            busy = true; let p = await probe(i.origin); busy = false; print = p
            if p == nil { err = "Ordinateur introuvable. Connecte-toi au même Wi-Fi que lui, puis réessaie." }
        }
    }
}

// ---- messagerie -------------------------------------------------------------------------
struct Avatar: View {
    let name: String; let color: Int; var size: CGFloat = 46; var online = false
    var body: some View {
        ZStack(alignment: .bottomTrailing) {
            Circle().fill(palette[((color % 8) + 8) % 8]).frame(width: size, height: size)
                .overlay(Text(name.split(separator: " ").prefix(2).compactMap { $0.first.map { String($0).uppercased() } }.joined()).foregroundStyle(.white).font(.headline))
            if online { Circle().fill(Color.green).frame(width: 12, height: 12).overlay(Circle().stroke(.background, lineWidth: 2)) }
        }.accessibilityHidden(true)
    }
}

struct Chats: View {
    @EnvironmentObject var hub: Hub
    @State private var filter = "all"
    @State private var compose = false
    @State private var secret = false
    @Binding var path: [Int64]
    var body: some View {
        NavigationStack(path: $path) {
            List {
                if !hub.online { Text("Pas de connexion. Tes messages partiront au retour.").font(.footnote) }
                Stories().listRowSeparator(.hidden)
                Picker("Filtre", selection: $filter) {
                    Text("Tout").tag("all"); Text("Non lus").tag("new"); Text("Groupes").tag("group")
                    if hub.convs.values.contains(where: \.secret) { Text("Secrètes").tag("secret") }
                    if hub.convs.values.contains(where: \.archived) { Text("Archives").tag("arch") }
                }.pickerStyle(.segmented)
                ForEach(hub.recent().filter { c in
                    let back = !c.archived || (c.unread > 0 && !c.muted)
                    switch filter { case "arch": return c.archived; case "new": return back && c.unread > 0; case "group": return back && c.group; case "secret": return back && c.secret; default: return back }
                }) { c in
                    NavigationLink(value: c.id) { Row(c: c) }
                        .swipeActions(edge: .leading) { Button(c.pinned ? "Désépingler" : "Épingler") { hub.ask("place", ["conv": c.id, "pin": !c.pinned]) }.tint(brand) }
                        .swipeActions(edge: .trailing) {
                            Button(c.archived ? "Désarchiver" : "Archiver") { hub.ask("place", ["conv": c.id, "archive": !c.archived]) }
                            Button(c.muted ? "Son" : "Silence") { hub.ask("mute", ["conv": c.id, "on": !c.muted]) }.tint(.gray)
                        }
                }
            }
            .listStyle(.plain)
            .navigationTitle("DEVSKY")
            .navigationDestination(for: Int64.self) { id in if let c = hub.convs[id] { ChatView(c: c) } }
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) { Button { compose = true } label: { Image(systemName: "square.and.pencil").accessibilityLabel("Nouvelle conversation") } }
            }
            .sheet(isPresented: $compose) {
                NavigationStack {
                    List {
                        Toggle("Secrète : chiffrée de bout en bout, liée à cet iPhone", isOn: $secret)
                        ForEach(hub.users.values.filter { $0.id != hub.me && !$0.gone }.sorted { $0.name < $1.name }) { u in
                            Button { compose = false
                                if secret { hub.openSecret(u.id) { if let id = $0 { path = [id] } } }
                                else { hub.ask("direct", ["user": u.id]) { r in if r["conv"] != nil { path = [r.int("conv")] } } }
                            } label: { HStack { Avatar(name: u.name, color: u.color, size: 36); Text(u.name) } }
                        }
                    }.navigationTitle(secret ? "Conversation secrète" : "Nouvelle conversation").toolbar { Button("Fermer") { compose = false } }
                }
            }
        }
    }
}

struct Row: View {
    @EnvironmentObject var hub: Hub
    let c: Conv
    var body: some View {
        let last = hub.thread(c.id).last, o = c.group ? nil : hub.other(c)
        HStack(spacing: 12) {
            Avatar(name: hub.title(c), color: c.group ? Int(c.id % 8) : o!.color, online: o.map { hub.present.contains($0.id) } ?? false)
            VStack(alignment: .leading, spacing: 2) {
                HStack {
                    if c.secret { Image(systemName: "lock.fill").foregroundStyle(.green).font(.caption).accessibilityLabel("Conversation secrète") }
                    Text(hub.title(c)).font(.headline).lineLimit(1)
                    Spacer()
                    if let last { Text(hour(last.at)).font(.caption).foregroundStyle(.secondary) }
                }
                HStack {
                    Text(!(hub.typing[c.id] ?? []).isEmpty ? "écrit…" : last.map { hub.preview($0) } ?? (c.secret ? "Conversation secrète" : "Dis bonjour"))
                        .font(.subheadline).foregroundStyle(.secondary).lineLimit(1)
                    Spacer()
                    if c.muted { Image(systemName: "bell.slash").font(.caption).foregroundStyle(.secondary) }
                    if c.pinned { Image(systemName: "pin.fill").font(.caption).foregroundStyle(.secondary) }
                    if c.unread > 0 { Text(c.unread > 99 ? "99+" : "\(c.unread)").font(.caption.bold()).foregroundStyle(.white).padding(.horizontal, 7).padding(.vertical, 2).background(c.muted ? Color.gray : brand, in: Capsule()) }
                }
            }
        }
    }
}

/// **gras**, __italique__, ~~barré~~, `code`, ||caché|| : jamais interprété autrement que comme du texte.
func styled(_ text: String, reveal: Bool) -> AttributedString {
    var out = AttributedString()
    let re = try! NSRegularExpression(pattern: #"\*\*([^*\n]+?)\*\*|__([^_\n]+?)__|~~([^~\n]+?)~~|\|\|([^|\n]+?)\|\||`([^`\n]+?)`"#)
    let ns = text as NSString; var at = 0
    for m in re.matches(in: text, range: NSRange(location: 0, length: ns.length)) {
        out += AttributedString(ns.substring(with: NSRange(location: at, length: m.range.location - at)))
        for g in 1...5 where m.range(at: g).location != NSNotFound {
            var piece = AttributedString(ns.substring(with: m.range(at: g)))
            switch g {
            case 1: piece.inlinePresentationIntent = .stronglyEmphasized
            case 2: piece.inlinePresentationIntent = .emphasized
            case 3: piece.strikethroughStyle = .single
            case 5: piece.inlinePresentationIntent = .code
            default: if !reveal { piece.foregroundColor = .clear; piece.backgroundColor = .gray }
            }
            out += piece
        }
        at = m.range.location + m.range.length
    }
    out += AttributedString(ns.substring(from: at))
    return out
}

struct ChatView: View {
    @EnvironmentObject var hub: Hub
    let c: Conv
    @State private var text = ""
    @State private var reply: Msg?
    @State private var info: String?
    @State private var picking = false
    @State private var typed = Date.distantPast
    var conv: Conv { hub.convs[c.id] ?? c }
    var body: some View {
        let cv = conv, thread = hub.thread(cv.id), mine = cv.members.first { $0.id == hub.me }
        let gate = cv.secret ? hub.secretState(cv) : (cv.locked && mine?.admin != true ? "locked" : "ok")
        ScrollViewReader { scroll in
            VStack(spacing: 0) {
                if let pin = cv.pins.last {
                    Button { withAnimation { scroll.scrollTo(pin, anchor: .center) } } label: {
                        Label(hub.msgs[pin].map { hub.preview($0) } ?? "Message épinglé", systemImage: "pin.fill").lineLimit(1).frame(maxWidth: .infinity, alignment: .leading).padding(10)
                    }.background(.bar)
                }
                ScrollView {
                    LazyVStack(spacing: 4) {
                        ForEach(thread) { raw in Bubble(c: cv, m: hub.view(raw), reply: { reply = $0 }).id(raw.id) }
                        ForEach(hub.queue.filter { $0.conv == cv.id }) { q in
                            HStack { Spacer(); Text(q.sealed ? "🔒 Message chiffré, en attente" : q.text).padding(10).background(brand.opacity(0.18), in: RoundedRectangle(cornerRadius: 16))
                                Image(systemName: q.err != nil ? "exclamationmark.circle" : "clock").accessibilityLabel(q.err ?? "En attente") }
                        }
                    }.padding(.horizontal, 10)
                }
                .onChange(of: thread.count) { _ in if let l = thread.last { withAnimation { scroll.scrollTo(l.id, anchor: .bottom) } }; hub.markRead(cv.id) }
                .onAppear { if let l = thread.last { scroll.scrollTo(l.id, anchor: .bottom) }; hub.markRead(cv.id) }
                if let info { Text(info).font(.footnote).frame(maxWidth: .infinity).padding(10).background(.bar).onTapGesture { self.info = nil } }
                if gate != "ok" {
                    HStack {
                        Text(gate == "locked" ? "Groupe d’annonces : seuls les administrateurs écrivent."
                             : gate == "wait" ? "En attente : \(hub.other(cv).name) doit ouvrir la conversation secrète sur son appareil."
                             : gate == "elsewhere" ? "Cette conversation secrète est liée à un autre de tes appareils."
                             : "\(hub.other(cv).name) te propose une conversation secrète, liée à cet iPhone seulement.")
                        if gate == "invite" { Button("Ouvrir ici") { hub.acceptSecret(cv) }.buttonStyle(.borderedProminent) }
                    }.padding().background(.bar)
                } else {
                    if let r = reply {
                        HStack { Text("Répondre à \(hub.user(r.from).name) : \(hub.preview(r))").font(.footnote).lineLimit(1); Spacer(); Button { reply = nil } label: { Image(systemName: "xmark").accessibilityLabel("Annuler") } }.padding(.horizontal)
                    }
                    HStack(alignment: .bottom) {
                        Button { picking = true } label: { Image(systemName: "paperclip").accessibilityLabel("Joindre") }.padding(8)
                        TextField("Écrire un message", text: $text, axis: .vertical).lineLimit(1...6).textFieldStyle(.roundedBorder)
                            .onChange(of: text) { t in
                                if t.count > 8000 { text = String(t.prefix(8000)) }
                                if !cv.secret, Date().timeIntervalSince(typed) > 3 { typed = Date(); hub.ask("typing", ["conv": cv.id]) }
                            }
                        Button { if !text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { hub.send(cv.id, text, reply: reply?.id ?? 0); text = ""; reply = nil } }
                            label: { Image(systemName: "paperplane.fill").accessibilityLabel("Envoyer") }.padding(8)
                    }.padding(8).background(.bar)
                }
            }
        }
        .toolbar(.hidden, for: .tabBar)
        .navigationTitle(hub.title(cv))
        .navigationBarTitleDisplayMode(.inline)
        .toolbar { if cv.secret { Button { let (e, code) = Secret.print(cv); info = "Empreinte du chiffrement :\n\(e)\n\(code)\nComparez-la sur vos deux appareils." } label: { Image(systemName: "checkmark.shield").accessibilityLabel("Vérifier le chiffrement") } } }
        .fileImporter(isPresented: $picking, allowedContentTypes: [.item]) { result in
            guard case .success(let url) = result else { return }
            let ok = url.startAccessingSecurityScopedResource(); defer { if ok { url.stopAccessingSecurityScopedResource() } }
            let size = (try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
            guard size <= 200_000_000, let data = try? Data(contentsOf: url) else { info = "Fichier trop lourd pour ce téléphone (200 Mo au plus)."; return }
            let mime = UTType(filenameExtension: url.pathExtension)?.preferredMIMEType ?? "application/octet-stream"
            info = "Envoi de \(url.lastPathComponent)…"
            Task { info = await hub.attach(cv.id, name: url.lastPathComponent, mime: mime, data: data) ?? "\(url.lastPathComponent) est envoyé." }
        }
    }
}

struct Bubble: View {
    @EnvironmentObject var hub: Hub
    let c: Conv; let m: Msg; let reply: (Msg) -> Void
    @State private var reveal = false
    @State private var shared: URL?
    var body: some View {
        if m.kind == "info" || m.kind == "call" {
            Text(m.kind == "call" ? "Appel de \(hub.user(m.from).name)" : m.text).font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.center).frame(maxWidth: .infinity).padding(6)
        } else {
            let mine = m.from == hub.me, admin = c.members.first { $0.id == hub.me }?.admin == true
            HStack {
                if mine { Spacer(minLength: 40) }
                VStack(alignment: .leading, spacing: 4) {
                    if c.group && !mine { Text(hub.user(m.from).name).font(.caption.bold()).foregroundStyle(palette[((hub.user(m.from).color % 8) + 8) % 8]) }
                    if !m.meta.str("status").isEmpty { Text("Réponse au statut : \(m.meta.str("status"))").font(.caption.italic()).foregroundStyle(brand) }
                    if m.meta.int("fwd") != 0 { Text("Transféré de \(hub.user(m.meta.int("fwd")).name)").font(.caption.italic()).foregroundStyle(brand) }
                    if m.reply != 0, let q = hub.msgs[m.reply] { Text("\(hub.user(q.from).name) : \(hub.preview(q))").font(.caption).lineLimit(2).padding(6).background(.quaternary, in: RoundedRectangle(cornerRadius: 8)) }
                    if m.del { Text("Message supprimé").italic().foregroundStyle(.secondary) }
                    else if m.kind == "code" { Text(m.text).font(.system(.footnote, design: .monospaced)).padding(10).background(Color(white: 0.1), in: RoundedRectangle(cornerRadius: 10)).foregroundStyle(Color(white: 0.92)) }
                    else if m.kind == "file" { Label(m.file?.name ?? "Fichier", systemImage: c.secret ? "lock.doc" : "doc").font(.headline) }
                    else if m.kind == "poll" { PollView(m: m) }
                    else if m.kind == "share" { Text("Application partagée : \(m.text)\n" + (m.meta.bool("on") ? "En direct, à essayer dans l’onglet Code" : "Partage terminé")).bold() }
                    else if m.kind == "feedback" { Text("Retour : \(m.text)") }
                    else { Text(styled(m.text, reveal: reveal)).foregroundStyle(m.locked ? .secondary : .primary).onTapGesture { reveal = true } }
                    HStack(spacing: 4) {
                        Spacer(minLength: 0)
                        if c.pins.contains(m.id) { Image(systemName: "pin.fill") }
                        if m.ttl > 0 { Image(systemName: "timer") }
                        Text((m.edited ? "modifié " : "") + hour(m.at))
                        if mine && !m.del {
                            let others = c.members.filter { $0.id != hub.me }
                            let seen = !others.isEmpty && others.allSatisfy { $0.read >= m.id }
                            Image(systemName: seen ? "checkmark.circle.fill" : "checkmark").accessibilityLabel(seen ? "lu" : "envoyé")
                        }
                    }.font(.caption2).foregroundStyle(.secondary)
                    if !m.react.isEmpty {
                        HStack { ForEach(m.react.keys.sorted(), id: \.self) { e in Button("\(e) \(m.react[e]!.count)") { hub.react(m, e) }.font(.caption).buttonStyle(.bordered) } }
                    }
                }
                .padding(.horizontal, 12).padding(.vertical, 8)
                .background(mine ? brand.opacity(0.18) : Color(.secondarySystemBackground), in: RoundedRectangle(cornerRadius: 16))
                .contextMenu {
                    if !m.del {
                        ControlGroup { ForEach(["👍", "❤️", "😂", "😮", "😢", "🙏"], id: \.self) { e in Button(e) { hub.react(m, e) } } }
                        Button { reply(m) } label: { Label("Répondre", systemImage: "arrowshape.turn.up.left") }
                        if !c.group || admin { Button { hub.ask("pin", ["msg": m.id, "on": !c.pins.contains(m.id)]) } label: { Label(c.pins.contains(m.id) ? "Détacher" : "Épingler", systemImage: "pin") } }
                        Button { hub.ask("save", ["msg": m.id, "on": !hub.saved.contains(m.id)]) } label: { Label(hub.saved.contains(m.id) ? "Retirer des enregistrés" : "Enregistrer", systemImage: "star") }
                        if m.kind == "text" { Button { UIPasteboard.general.string = m.text } label: { Label("Copier", systemImage: "doc.on.doc") } }
                        if m.kind == "file" { Button { Task { await open() } } label: { Label("Ouvrir le fichier", systemImage: "square.and.arrow.up") } }
                        if mine || admin { Button(role: .destructive) { hub.ask("delete", ["msg": m.id]) } label: { Label("Supprimer pour tout le monde", systemImage: "trash") } }
                    }
                }
                if !mine { Spacer(minLength: 40) }
            }
            .sheet(item: Binding(get: { shared.map { Shared(url: $0) } }, set: { shared = $0?.url })) { ShareSheet(url: $0.url) }
        }
    }
    func open() async {
        guard let data = try? await hub.fetch(m), let f = m.file else { return }
        let url = FileManager.default.temporaryDirectory.appendingPathComponent(f.name.replacingOccurrences(of: "/", with: "_"))
        try? data.write(to: url, options: [.atomic, .completeFileProtection]); shared = url
    }
}
struct Shared: Identifiable { let url: URL; var id: String { url.path } }
struct ShareSheet: UIViewControllerRepresentable {
    let url: URL
    func makeUIViewController(context: Context) -> UIActivityViewController { UIActivityViewController(activityItems: [url], applicationActivities: nil) }
    func updateUIViewController(_ v: UIActivityViewController, context: Context) {}
}

struct PollView: View {
    @EnvironmentObject var hub: Hub
    let m: Msg
    var body: some View {
        let opts = m.meta["options"] as? [String] ?? [], closed = m.meta.bool("closed")
        let total = Set(m.votes.values.flatMap { $0 }).count, voted = m.votes.values.contains { $0.contains(hub.me) }
        VStack(alignment: .leading, spacing: 6) {
            Text(m.text).font(.headline)
            Text((closed ? "Sondage clos" : m.meta.bool("multi") ? "Plusieurs réponses possibles" : "Une seule réponse") + " · \(total) votant" + (total > 1 ? "s" : "")).font(.caption).foregroundStyle(.secondary)
            ForEach(opts.indices, id: \.self) { i in
                let n = m.votes[i]?.count ?? 0
                Button { hub.vote(m, i) } label: {
                    HStack { Text(opts[i]); Spacer(); if voted || closed { Text("\(total > 0 ? n * 100 / total : 0) %") } }.frame(maxWidth: .infinity)
                }.buttonStyle(.bordered).disabled(closed)
            }
            if m.from == hub.me && !closed { Button("Clore le sondage") { hub.ask("poll.close", ["msg": m.id]) }.font(.footnote) }
        }
    }
}
