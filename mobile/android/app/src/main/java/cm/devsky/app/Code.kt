// DEVSKY — Code.kt — l'onglet « Code », comme la page web vue depuis un appareil invité :
// les applications que l'équipe fait essayer, les réunions en cours, l'envoi direct
// (réservé au programme d'un ordinateur) et les retours des testeurs.
package cm.devsky.app

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONObject

private fun plural(n: Int, one: String, many: String) = "$n ${if (n > 1) many else one}"

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun CodeTab(hub: Hub, open: (Long) -> Unit) {
    var page by rememberSaveable { mutableStateOf("") }
    BackHandler(page.isNotEmpty()) { page = "" }
    val live = hub.allMsgs("share").filter { it.meta.optBoolean("on") }
    val pages = listOf(
        Triple("apps", Icons.Default.Code, "Applications") to if (live.isNotEmpty()) plural(live.size, "partagée en direct", "partagées en direct") else "Faire tester sans déployer",
        Triple("meet", Icons.Default.Videocam, "Réunions") to if (hub.calls.isNotEmpty()) plural(hub.calls.size, "en cours", "en cours") else "Voix, caméra et écran",
        Triple("files", Icons.Default.Bolt, "Envoi direct") to "Gros fichiers et dossiers",
        Triple("back", Icons.Default.Flag, "Retours") to hub.allMsgs("feedback").size.let { if (it > 0) plural(it, "retour reçu", "retours reçus") else "Ce que disent les testeurs" },
    )
    val title = pages.firstOrNull { it.first.first == page }?.first?.third ?: "Code"
    Scaffold(topBar = { TopAppBar(title = { Text(title, fontWeight = FontWeight.Bold) }, navigationIcon = { if (page.isNotEmpty()) IconButton({ page = "" }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Retour") } }) }) { pad ->
        Column(Modifier.padding(pad)) {
            when (page) {
                "" -> pages.forEach { (p, sub) -> Row(Modifier.fillMaxWidth().clickable { page = p.first }.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Icon(p.second, null, tint = MaterialTheme.colorScheme.primary); Column(Modifier.padding(start = 16.dp)) { Text(p.third, fontWeight = FontWeight.SemiBold); Text(sub, fontSize = 14.sp, color = MaterialTheme.colorScheme.onSurfaceVariant) }
                } }
                "apps" -> Apps(hub, live)
                "meet" -> Meet(hub, open)
                "files" -> Lead("D’ordinateur à ordinateur, chiffré, à la vitesse de votre réseau. Cet envoi part du programme DEVSKY installé sur un ordinateur. Depuis ce téléphone, joins plutôt le fichier dans une conversation.")
                "back" -> Feedback(hub, open)
            }
        }
    }
}

@Composable
private fun Lead(text: String) = Text(text, Modifier.padding(16.dp), color = MaterialTheme.colorScheme.onSurfaceVariant)

@Composable
private fun Panel(icon: ImageVector? = null, content: @Composable ColumnScope.() -> Unit) =
    Card(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp)) { Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) { if (icon != null) Icon(icon, null, tint = MaterialTheme.colorScheme.primary); content() } }

@Composable
private fun Apps(hub: Hub, live: List<Msg>) {
    val ctx = LocalContext.current
    Lead("Les applications que ton équipe te fait essayer en ce moment, sans rien installer.")
    if (live.isEmpty()) Panel { Text("Rien en direct. Tu verras ici les applications dès que quelqu’un en partage une.") }
    LazyColumn { items(live, key = { it.id }) { m -> Panel(Icons.Default.Code) {
        Text(m.text, fontWeight = FontWeight.SemiBold); Text("En direct maintenant", color = Color(0xFF1B7350), fontSize = 13.sp)
        Text("Dans ${hub.convs[m.conv]?.let { hub.title(it) } ?: "une conversation"}, partagée par ${hub.user(m.from).name}", fontSize = 13.sp)
        Button({ hub.ask("share.open", JSONObject().put("share", m.id)) { r ->
            if (r.has("url")) runCatching { ctx.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(r.getString("url"))).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }.onFailure { hub.note = "Aucun navigateur pour ouvrir l’application." }
            else hub.note = r.optString("err", "Ce partage est terminé.")
        } }) { Text("Essayer") }
    } } }
}

@Composable
private fun Meet(hub: Hub, open: (Long) -> Unit) {
    Lead("Voix, caméra et écran, jusqu’à 8 appareils sur le même réseau. Sur téléphone, les réunions se rejoignent pour l’instant depuis le navigateur, en ouvrant DEVSKY à l’adresse de l’ordinateur qui héberge.")
    if (hub.calls.isEmpty()) Panel { Text("Aucune réunion en cours.") }
    hub.calls.values.filter { hub.convs.containsKey(it.conv) }.forEach { c -> Panel(Icons.Default.Videocam) {
        Text(hub.title(hub.convs[c.conv]!!), fontWeight = FontWeight.SemiBold)
        Text(c.peers.joinToString(", ") { hub.user(it).name }, fontSize = 13.sp)
        OutlinedButton({ open(c.conv) }) { Text("Ouvrir la conversation") }
    } }
}

@Composable
private fun Feedback(hub: Hub, open: (Long) -> Unit) {
    val list = hub.allMsgs("feedback")
    Lead("Pendant un essai, le bouton « Signaler » apparaît dans l’application. Chaque retour arrive ici et dans la conversation, avec la page concernée.")
    if (list.isEmpty()) Panel { Text("Aucun retour pour l’instant.") }
    LazyColumn { items(list, key = { it.id }) { m -> Panel {
        Row(verticalAlignment = Alignment.CenterVertically) { val u = hub.user(m.from); Avatar(u.name, u.color, 32); Column(Modifier.padding(start = 10.dp)) { Text(u.name, fontWeight = FontWeight.SemiBold); Text(listOfNotNull(m.meta.optString("app").ifEmpty { null }, m.meta.optString("page").ifEmpty { null }).joinToString(" · ").ifEmpty { "Retour" }, fontSize = 12.sp) } }
        Text(m.text)
        TextButton({ open(m.conv) }) { Text("Voir dans la conversation") }
    } } }
}

