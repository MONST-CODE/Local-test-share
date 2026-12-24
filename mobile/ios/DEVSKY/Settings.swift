// DEVSKY — Settings.swift — Paramètres, rangés comme ceux de la page web : profil,
// confidentialité, appareils, messages enregistrés, avancé. Pas de réglage qui ne
// ferait rien sur un téléphone.
import SwiftUI

struct SettingsView: View {
    @EnvironmentObject var hub: Hub
    var body: some View {
        let u = hub.user(hub.me)
        NavigationStack {
            List {
                NavigationLink { ProfileView() } label: {
                    HStack(spacing: 16) { Avatar(name: u.name, color: u.color, size: 60, online: hub.online && !hub.hidden)
                        VStack(alignment: .leading) { Text(u.name).font(.title2.bold()); Text(u.about.isEmpty ? "Ajoute une présentation" : u.about).foregroundStyle(.secondary) } }
                }
                NavigationLink { PrivacyView() } label: { Label { VStack(alignment: .leading) { Text("Confidentialité"); Text("Présence, personnes bloquées").font(.caption).foregroundStyle(.secondary) } } icon: { Image(systemName: "lock") } }
                NavigationLink { DevicesView() } label: { Label { VStack(alignment: .leading) { Text("Appareils"); Text("Où ton compte est ouvert").font(.caption).foregroundStyle(.secondary) } } icon: { Image(systemName: "iphone") } }
                NavigationLink { SavedView() } label: { Label { VStack(alignment: .leading) { Text("Messages enregistrés"); Text("Ce que tu as mis de côté").font(.caption).foregroundStyle(.secondary) } } icon: { Image(systemName: "star") } }
                NavigationLink { AdvancedView() } label: { Label { VStack(alignment: .leading) { Text("Avancé"); Text("Sécurité, ordinateur, version").font(.caption).foregroundStyle(.secondary) } } icon: { Image(systemName: "gearshape") } }
            }.navigationTitle("Paramètres")
        }
    }
}

struct ProfileView: View {
    @EnvironmentObject var hub: Hub
    @State private var name = ""
    @State private var about = ""
    @State private var color = 0
    var body: some View {
        Form {
            Section("Nom affiché") {
                TextField("Nom", text: $name).onChange(of: name) { if $0.count > 48 { name = String($0.prefix(48)) } }
                Picker("Couleur", selection: $color) { ForEach(0..<8, id: \.self) { i in Circle().fill(palette[i]).frame(width: 18, height: 18).tag(i) } }.pickerStyle(.segmented)
                Button("Enregistrer le nom") { hub.ask("rename", ["name": name.trimmingCharacters(in: .whitespaces), "color": color]) { hub.note = $0["err"] as? String ?? "Profil enregistré" } }
                    .disabled(name.trimmingCharacters(in: .whitespaces).isEmpty)
            }
            Section("Présentation") {
                TextField("Quelques mots", text: $about, axis: .vertical).lineLimit(1...3).onChange(of: about) { if $0.count > 140 { about = String($0.prefix(140)) } }
                Button("Enregistrer la présentation") { hub.ask("about", ["text": about.trimmingCharacters(in: .whitespaces)]) { hub.note = $0["err"] as? String ?? "Présentation enregistrée" } }
            }
        }
        .navigationTitle("Profil")
        .onAppear { let u = hub.user(hub.me); name = u.name; about = u.about; color = ((u.color % 8) + 8) % 8 }
    }
}

struct PrivacyView: View {
    @EnvironmentObject var hub: Hub
    var body: some View {
        Form {
            Section(footer: Text("Personne ne voit quand tu es en ligne. En retour, tu ne vois ni la présence des autres ni qui regarde tes statuts.")) {
                Toggle("Cacher ma présence", isOn: Binding(get: { hub.hidden }, set: { hub.ask("hide", ["on": $0]) }))
            }
            Section("Personnes bloquées") {
                if hub.blocked.isEmpty { Text("Personne.") }
                ForEach(hub.blocked, id: \.self) { id in HStack { Text(hub.user(id).name); Spacer(); Button("Débloquer") { hub.ask("block", ["user": id, "on": false]) } } }
            }
            Section("Bloquer quelqu’un") {
                ForEach(hub.users.values.filter { $0.id != hub.me && !$0.gone && !hub.blocked.contains($0.id) }.sorted { $0.name < $1.name }) { u in
                    HStack { Text(u.name); Spacer(); Button("Bloquer", role: .destructive) { hub.ask("block", ["user": u.id, "on": true]) { hub.note = $0["err"] as? String ?? "\(u.name) est bloqué : ni messages, ni présence, ni statuts." } } }
                }
            }
        }.navigationTitle("Confidentialité")
    }
}

struct DevicesView: View {
    @EnvironmentObject var hub: Hub
    @State private var list: [JSON]?
    func load() { hub.ask("devices") { list = $0.list("list") as? [JSON] ?? [] } }
    var body: some View {
        List {
            Text("Si tu as perdu un appareil, déconnecte-le ici : il devra recevoir une nouvelle invitation.").foregroundStyle(.secondary)
            if let list {
                ForEach(list.indices, id: \.self) { i in let d = list[i]
                    HStack {
                        VStack(alignment: .leading) { Text(d.str("name")).bold(); Text(d.bool("here") ? "Cet appareil" : "Vu le " + Date(timeIntervalSince1970: Double(d.int("seen")) / 1000).formatted(date: .abbreviated, time: .shortened)).font(.caption) }
                        Spacer()
                        if !d.bool("here") { Button("Déconnecter", role: .destructive) { hub.ask("device.off", ["device": d.str("id")]) { hub.note = $0["err"] as? String ?? "Appareil déconnecté"; load() } } }
                    }
                }
                if list.count > 1 { Button("Déconnecter tous les autres", role: .destructive) { hub.ask("devices.off") { hub.note = $0["err"] as? String ?? "Les autres appareils sont déconnectés"; load() } } }
            } else { ProgressView() }
        }.navigationTitle("Appareils").onAppear(perform: load)
    }
}

struct SavedView: View {
    @EnvironmentObject var hub: Hub
    @State private var list: [Msg]?
    var body: some View {
        List {
            if let list {
                if list.isEmpty { Text("Rien pour l’instant. Garde un message important avec « Enregistrer » dans son menu.") }
                ForEach(list) { m in
                    VStack(alignment: .leading, spacing: 4) {
                        Text("\(hub.user(m.from).name) · \(hub.convs[m.conv].map { hub.title($0) } ?? "")").font(.caption).foregroundStyle(brand)
                        Text(hub.preview(m))
                    }.swipeActions { Button("Retirer", role: .destructive) { hub.ask("save", ["msg": m.id, "on": false]) } }
                }
            } else { ProgressView() }
        }
        .navigationTitle("Messages enregistrés")
        .onAppear(perform: load).onChange(of: hub.saved.count) { _ in load() }
    }
    func load() { hub.ask("saved") { r in list = (r.list("msgs") as? [JSON] ?? []).map(parseMsg) } }
}

struct AdvancedView: View {
    @EnvironmentObject var hub: Hub
    var body: some View {
        List {
            Section("Ce qui est protégé") {
                Text("La liaison avec l’ordinateur qui héberge est chiffrée, et cet iPhone ne fait confiance qu’au certificat vérifié à l’entrée. Ta session est rangée dans le trousseau de l’iPhone. Les messages sont chiffrés sur le disque de l’ordinateur. Les conversations secrètes sont chiffrées de bout en bout ; leur clé reste dans la puce de sécurité de cet iPhone : même l’ordinateur qui héberge ne peut pas les lire.").font(.footnote)
            }
            Section("Ordinateur qui héberge") {
                Text(hub.keep.origin ?? "").font(.footnote)
                Text(stride(from: 0, to: (hub.keep.pin ?? "").count, by: 4).map { String((hub.keep.pin ?? "").dropFirst($0).prefix(4)) }.joined(separator: " ")).font(.system(.caption, design: .monospaced))
            }
            Section("Notifications") {
                Text("Cet iPhone reçoit les messages tant que DEVSKY est ouvert. Application fermée, rien n’arrive : il faudrait un serveur en ligne, et DEVSKY reste sur ton réseau.").font(.footnote)
            }
            Text("Version \(Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "")").font(.footnote).foregroundStyle(.secondary)
            Button("Se déconnecter de cet iPhone", role: .destructive) { hub.logout() }
        }.navigationTitle("Avancé")
    }
}
