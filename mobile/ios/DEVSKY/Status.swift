// DEVSKY — Status.swift — statuts de 24 heures, comme web/status.js : regarder (suite
// des statuts d'une personne puis de la suivante), répondre, publier un texte sur
// fond de couleur ou une photo, la cacher à certaines personnes.
import PhotosUI
import SwiftUI

/// Les huit fonds de web/app.css (.c0 à .c7), avec leurs noms.
let statusColors: [Color] = [0xA4552B, 0x7A4A8C, 0x1F6F78, 0x3F6B38, 0x8A3B4C, 0x4A5A8C, 0x80641A, 0x5E534D].map {
    Color(red: Double(($0 >> 16) & 255) / 255, green: Double(($0 >> 8) & 255) / 255, blue: Double($0 & 255) / 255)
}
let statusNames = ["Cuivre", "Violet", "Bleu vert", "Vert", "Grenat", "Bleu", "Ocre", "Brun"]

struct Watch: Identifiable { let order: [Int64]; let first: Int64; var id: Int64 { first } }

struct Stories: View {
    @EnvironmentObject var hub: Hub
    @State private var watching: Watch?
    @State private var making = false
    var body: some View {
        let order = hub.stories(), mine = hub.statusOf(hub.me), me = hub.user(hub.me)
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 14) {
                Button { if mine.isEmpty { making = true } else { watching = Watch(order: [hub.me], first: hub.me) } } label: {
                    VStack {
                        ZStack(alignment: .bottomTrailing) {
                            Avatar(name: me.name, color: me.color, size: 50).padding(3).overlay(Circle().stroke(mine.isEmpty ? .clear : .gray, lineWidth: 2))
                            Image(systemName: "plus.circle.fill").foregroundStyle(brand).background(Circle().fill(.background)).onTapGesture { making = true }.accessibilityLabel("Nouveau statut")
                        }
                        Text("Mon statut").font(.caption).lineLimit(1)
                    }.frame(width: 66)
                }.buttonStyle(.plain)
                ForEach(order, id: \.self) { id in
                    let u = hub.user(id), fresh = hub.statusOf(id).contains { !$0.seen }
                    Button { watching = Watch(order: order, first: id) } label: {
                        VStack { Avatar(name: u.name, color: u.color, size: 50).padding(3).overlay(Circle().stroke(fresh ? brand : .gray.opacity(0.5), lineWidth: 2))
                            Text(u.name).font(.caption).fontWeight(fresh ? .semibold : .regular).lineLimit(1) }.frame(width: 66)
                    }.buttonStyle(.plain)
                }
            }.padding(.horizontal, 4)
        }
        .fullScreenCover(item: $watching) { w in StatusViewer(order: w.order, first: w.first) }
        .sheet(isPresented: $making) { StatusComposer() }
    }
}

struct StatusViewer: View {
    @EnvironmentObject var hub: Hub
    @Environment(\.dismiss) private var dismiss
    let order: [Int64]; let first: Int64
    @State private var turn = 0
    @State private var list: [Status] = []
    @State private var at = 0
    @State private var spent: Double = 0
    @State private var hold = false
    @State private var reply = ""
    @State private var photo: UIImage?
    @State private var views = false
    let tick = Timer.publish(every: 0.05, on: .main, in: .common).autoconnect()

    func step(_ n: Int) {
        if list.indices.contains(at + n) { at += n; spent = 0; return }
        var t = turn + n
        while order.indices.contains(t) && hub.statusOf(order[t]).isEmpty { t += n }
        guard order.indices.contains(t) else { if n > 0 { dismiss() } else { spent = 0 }; return }
        turn = t; list = hub.statusOf(order[t]); at = n > 0 ? max(0, list.firstIndex { !$0.seen } ?? 0) : list.count - 1; spent = 0
    }
    var body: some View {
        VStack(spacing: 8) {
            if let s = list.indices.contains(at) ? list[at] : nil {
                let mine = s.user == hub.me, u = hub.user(s.user), total = s.file != nil ? 6.0 : min(12, 4 + Double(s.text.count) * 0.045)
                HStack(spacing: 4) { ForEach(list.indices, id: \.self) { i in ProgressView(value: i < at ? 1 : i == at ? min(1, spent / total) : 0).tint(.white) } }.padding(.horizontal)
                HStack {
                    Avatar(name: u.name, color: u.color, size: 36)
                    VStack(alignment: .leading) { Text(mine ? "Mon statut" : u.name).bold(); Text("\(hour(s.at)), \(at + 1) sur \(list.count)").font(.caption).opacity(0.7) }
                    Spacer()
                    Button { dismiss() } label: { Image(systemName: "xmark").padding(8) }.accessibilityLabel("Fermer")
                }.foregroundStyle(.white).padding(.horizontal)
                // Toucher à gauche : revenir ; ailleurs : avancer. Garder le doigt posé met en pause.
                GeometryReader { g in
                    ZStack {
                        (s.file != nil ? Color.black : statusColors[((s.color % 8) + 8) % 8])
                        if s.file != nil {
                            if let photo { Image(uiImage: photo).resizable().scaledToFit().accessibilityLabel(s.text.isEmpty ? "Photo de \(mine ? "mon statut" : u.name)" : s.text) } else { ProgressView().tint(.white) }
                            if !s.text.isEmpty { VStack { Spacer(); Text(s.text).foregroundStyle(.white).padding().frame(maxWidth: .infinity).background(.black.opacity(0.5)) } }
                        } else { Text(s.text).font(s.text.count > 140 ? .title3 : .title).fontWeight(.medium).foregroundStyle(.white).multilineTextAlignment(.center).padding(28) }
                    }
                    .contentShape(Rectangle())
                    .gesture(SpatialTapGesture().onEnded { v in step(v.location.x < g.size.width / 3 ? -1 : 1) }) // iOS 16
                    .onLongPressGesture(minimumDuration: 0.35, perform: {}, onPressingChanged: { hold = $0 })
                }
                if mine {
                    HStack {
                        let n = s.views?.count ?? 0
                        Button(s.views == nil ? "Vues masquées" : n > 0 ? "Vu par \(n) \(n > 1 ? "personnes" : "personne")" : "Pas encore vu") { views = true }
                        Spacer()
                        Button("Supprimer", role: .destructive) {
                            hub.ask("status.delete", ["status": s.id]) { r in
                                guard r["err"] == nil else { return }
                                hub.statuses[s.id] = nil; hub.note = "Statut supprimé"; list = hub.statusOf(s.user)
                                if list.isEmpty { dismiss() } else { at = min(at, list.count - 1) }
                            }
                        }
                    }.padding().foregroundStyle(.white)
                } else {
                    HStack {
                        TextField("Répondre à \(u.name)", text: $reply).textFieldStyle(.roundedBorder).onChange(of: reply) { hold = !$0.isEmpty }
                        Button { let t = reply.trimmingCharacters(in: .whitespacesAndNewlines); if !t.isEmpty { hub.replyStatus(s, t); reply = ""; hold = false } } label: { Image(systemName: "paperplane.fill").foregroundStyle(.white) }.accessibilityLabel("Envoyer")
                    }.padding()
                }
            }
        }
        .background(Color.black.ignoresSafeArea())
        .onAppear { turn = max(0, order.firstIndex(of: first) ?? 0); list = hub.statusOf(order.isEmpty ? first : order[turn]); at = max(0, list.firstIndex { !$0.seen } ?? 0); if list.isEmpty { dismiss() } }
        .onChange(of: list.indices.contains(at) ? list[at].id : 0) { _ in load() }
        .onAppear { load() }
        .onReceive(tick) { _ in
            guard list.indices.contains(at), !hold, !views else { return }
            let s = list[at]; if s.file != nil && photo == nil { return }
            spent += 0.05; if spent >= (s.file != nil ? 6 : min(12, 4 + Double(s.text.count) * 0.045)) { step(1) }
        }
        .alert(list.indices.contains(at) && list[at].views == nil ? "Vues masquées" : "Vu par", isPresented: $views) { Button("Fermer") {} } message: {
            if list.indices.contains(at) { let s = list[at]
                Text(s.views == nil ? "Tu caches ta présence, donc tu ne vois pas qui regarde tes statuts. Ce choix se change dans Confidentialité."
                     : s.views!.isEmpty ? "Personne ne l’a encore ouvert." : s.views!.map { "\(hub.user($0.0).name), \(hour($0.1))" }.joined(separator: "\n") + "\nUne personne qui cache sa présence n’apparaît pas ici."
                     + (s.except > 0 ? "\nCaché à \(s.except) \(s.except > 1 ? "personnes" : "personne")." : "")) }
        }
    }
    func load() {
        guard list.indices.contains(at) else { return }
        let s = list[at]; hub.seeStatus(s); photo = nil
        guard let f = s.file, let link = hub.link else { return }
        let token = hub.keep.token
        Task { if let d = try? await link.download(f.id, token: token), let img = UIImage(data: d), list.indices.contains(at), list[at].id == s.id { photo = img } }
    }
}

/// Réduit une photo comme la page web (1440 px au plus) : un statut se charge vite, même en Wi-Fi faible.
func shrink(_ data: Data, max side: CGFloat = 1440) -> Data? {
    guard let img = UIImage(data: data) else { return nil }
    let k = min(1, side / max(img.size.width, img.size.height)), size = CGSize(width: img.size.width * k, height: img.size.height * k)
    return UIGraphicsImageRenderer(size: size).image { _ in img.draw(in: CGRect(origin: .zero, size: size)) }.jpegData(compressionQuality: 0.72)
}

struct StatusComposer: View {
    @EnvironmentObject var hub: Hub
    @Environment(\.dismiss) private var dismiss
    @AppStorage("stcolor") private var color = 0
    @AppStorage("sthide") private var hiddenRaw = ""
    @State private var text = ""
    @State private var item: PhotosPickerItem?
    @State private var photo: Data?
    @State private var err: String?
    @State private var busy = false
    @State private var cid = uid()
    var hidden: Set<Int64> { Set(hiddenRaw.split(separator: ",").compactMap { Int64($0) }) }
    var body: some View {
        let others = hub.users.values.filter { $0.id != hub.me && !$0.gone }.sorted { $0.name < $1.name }
        NavigationStack {
            Form {
                Section {
                    if let photo, let img = UIImage(data: photo) { Image(uiImage: img).resizable().scaledToFit().frame(maxHeight: 220) }
                    else {
                        TextField("Quoi de neuf ?", text: $text, axis: .vertical).lineLimit(4...8).foregroundStyle(.white).padding().background(statusColors[color], in: RoundedRectangle(cornerRadius: 12))
                        HStack { ForEach(0..<8, id: \.self) { i in Circle().fill(statusColors[i]).frame(width: 30, height: 30).overlay(Circle().stroke(.primary, lineWidth: i == color ? 3 : 0)).onTapGesture { color = i }.accessibilityLabel(statusNames[i]).accessibilityAddTraits(i == color ? .isSelected : []) } }
                    }
                    if photo != nil { TextField("Ajouter une légende", text: $text) }
                    PhotosPicker(selection: $item, matching: .images) { Text(photo == nil ? "Photo" : "Changer de photo") }
                    if photo != nil { Button("Retirer la photo", role: .destructive) { photo = nil; item = nil } }
                }
                if !others.isEmpty {
                    let n = others.filter { hidden.contains($0.id) }.count
                    Section(header: Text(n > 0 ? "Caché à \(n) \(n > 1 ? "personnes" : "personne")" : "Visible par tout le groupe"), footer: Text("Décoche les personnes qui ne doivent pas le voir. Elles ne seront pas prévenues.")) {
                        ForEach(others) { u in Toggle(isOn: Binding(get: { !hidden.contains(u.id) }, set: { on in var h = hidden; if on { h.remove(u.id) } else { h.insert(u.id) }; hiddenRaw = h.map(String.init).joined(separator: ",") })) { Text(u.name) } }
                    }
                }
                if let err { Text(err).foregroundStyle(.red) }
            }
            .navigationTitle("Nouveau statut").navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Annuler") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    Button(photo.map { "Publier, \($0.count / 1024) Ko" } ?? "Publier") {
                        if photo == nil && text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { err = "Écris quelque chose ou choisis une photo."; return }
                        busy = true; err = nil
                        Task {
                            let e = await hub.postStatus(cid: cid, text: String(text.prefix(480)), color: color, photo: photo, except: others.map(\.id).filter { hidden.contains($0) })
                            busy = false
                            if let e { err = e } else { hub.note = "Statut publié pour 24 heures"; dismiss() }
                        }
                    }.disabled(busy)
                }
            }
            .onChange(of: item) { i in Task { if let d = try? await i?.loadTransferable(type: Data.self) { photo = shrink(d); if photo == nil { err = "Cette image est illisible." } } } }
        }
    }
}
