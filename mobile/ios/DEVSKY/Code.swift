// DEVSKY — Code.swift — l'onglet « Code », comme la page web vue depuis un appareil invité :
// les applications que l'équipe fait essayer, les réunions en cours, l'envoi direct
// (réservé au programme d'un ordinateur) et les retours des testeurs.
import SwiftUI

private func plural(_ n: Int, _ one: String, _ many: String) -> String { "\(n) \(n > 1 ? many : one)" }

struct CodeView: View {
    @EnvironmentObject var hub: Hub
    let open: (Int64) -> Void
    @Environment(\.openURL) private var openURL
    var body: some View {
        let live = hub.allMsgs("share").filter { $0.meta.bool("on") }, back = hub.allMsgs("feedback")
        NavigationStack {
            List {
                NavigationLink { page("Applications", "Les applications que ton équipe te fait essayer en ce moment, sans rien installer.") {
                    if live.isEmpty { Text("Rien en direct. Tu verras ici les applications dès que quelqu’un en partage une.") }
                    ForEach(live) { m in
                        VStack(alignment: .leading, spacing: 6) {
                            Text(m.text).font(.headline); Text("En direct maintenant").font(.caption).foregroundStyle(.green)
                            Text("Dans \(hub.convs[m.conv].map { hub.title($0) } ?? "une conversation"), partagée par \(hub.user(m.from).name)").font(.caption)
                            Button("Essayer") { hub.ask("share.open", ["share": m.id]) { r in
                                if let u = (r["url"] as? String).flatMap(URL.init(string:)) { openURL(u) } else { hub.note = r["err"] as? String ?? "Ce partage est terminé." }
                            } }.buttonStyle(.borderedProminent)
                        }
                    }
                } } label: { row("chevron.left.forwardslash.chevron.right", "Applications", live.isEmpty ? "Faire tester sans déployer" : plural(live.count, "partagée en direct", "partagées en direct")) }
                NavigationLink { page("Réunions", "Voix, caméra et écran, jusqu’à 8 appareils sur le même réseau. Sur téléphone, les réunions se rejoignent pour l’instant depuis le navigateur, en ouvrant DEVSKY à l’adresse de l’ordinateur qui héberge.") {
                    if hub.calls.isEmpty { Text("Aucune réunion en cours.") }
                    ForEach(Array(hub.calls.values.filter { hub.convs[$0.conv] != nil }), id: \.conv) { c in
                        VStack(alignment: .leading) { Text(hub.title(hub.convs[c.conv]!)).font(.headline); Text(c.peers.map { hub.user($0).name }.joined(separator: ", ")).font(.caption)
                            Button("Ouvrir la conversation") { open(c.conv) } }
                    }
                } } label: { row("video", "Réunions", hub.calls.isEmpty ? "Voix, caméra et écran" : plural(hub.calls.count, "en cours", "en cours")) }
                NavigationLink { page("Envoi direct", "D’ordinateur à ordinateur, chiffré, à la vitesse de votre réseau. Cet envoi part du programme DEVSKY installé sur un ordinateur. Depuis ce téléphone, joins plutôt le fichier dans une conversation.") { EmptyView() } }
                    label: { row("bolt", "Envoi direct", "Gros fichiers et dossiers") }
                NavigationLink { page("Retours", "Pendant un essai, le bouton « Signaler » apparaît dans l’application. Chaque retour arrive ici et dans la conversation, avec la page concernée.") {
                    if back.isEmpty { Text("Aucun retour pour l’instant.") }
                    ForEach(back) { m in
                        VStack(alignment: .leading, spacing: 4) {
                            HStack { Avatar(name: hub.user(m.from).name, color: hub.user(m.from).color, size: 30); VStack(alignment: .leading) { Text(hub.user(m.from).name).bold(); Text([m.meta.str("app"), m.meta.str("page")].filter { !$0.isEmpty }.joined(separator: " · ")).font(.caption) } }
                            Text(m.text); Button("Voir dans la conversation") { open(m.conv) }.font(.footnote)
                        }
                    }
                } } label: { row("flag", "Retours", back.isEmpty ? "Ce que disent les testeurs" : plural(back.count, "retour reçu", "retours reçus")) }
            }.navigationTitle("Code")
        }
    }
    private func row(_ icon: String, _ title: String, _ sub: String) -> some View {
        HStack(spacing: 14) { Image(systemName: icon).foregroundStyle(brand).frame(width: 28); VStack(alignment: .leading) { Text(title).font(.headline); Text(sub).font(.subheadline).foregroundStyle(.secondary) } }
    }
    private func page<C: View>(_ title: String, _ lead: String, @ViewBuilder _ content: () -> C) -> some View {
        List { Text(lead).foregroundStyle(.secondary); content() }.navigationTitle(title)
    }
}
