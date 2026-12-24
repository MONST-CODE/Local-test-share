// DEVSKY — Settings.kt — Paramètres, rangés comme ceux de la page web : profil,
// confidentialité, appareils, messages enregistrés, avancé. Pas de réglage qui ne
// ferait rien sur un téléphone.
package cm.devsky.app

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
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.json.JSONArray
import org.json.JSONObject

private data class Section(val key: String, val icon: ImageVector, val title: String, val sub: String)
private val SECTIONS = listOf(
    Section("me", Icons.Default.Person, "Profil", "Nom, présentation"),
    Section("safe", Icons.Default.Lock, "Confidentialité", "Présence, personnes bloquées"),
    Section("dev", Icons.Default.PhoneAndroid, "Appareils", "Où ton compte est ouvert"),
    Section("saved", Icons.Default.Star, "Messages enregistrés", "Ce que tu as mis de côté"),
    Section("adv", Icons.Default.Settings, "Avancé", "Sécurité, ordinateur, version"),
)

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SettingsTab(hub: Hub) {
    var sect by rememberSaveable { mutableStateOf("") }
    BackHandler(sect.isNotEmpty()) { sect = "" }
    Scaffold(topBar = { TopAppBar(title = { Text(SECTIONS.firstOrNull { it.key == sect }?.title ?: "Paramètres", fontWeight = FontWeight.Bold) },
        navigationIcon = { if (sect.isNotEmpty()) IconButton({ sect = "" }) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Retour") } }) }) { pad ->
        Column(Modifier.padding(pad).fillMaxSize()) {
            when (sect) {
                "" -> {
                    val u = hub.user(hub.me)
                    Row(Modifier.fillMaxWidth().clickable { sect = "me" }.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                        Avatar(u.name, u.color, 60, online = hub.online && !hub.hidden)
                        Column(Modifier.padding(start = 16.dp)) { Text(u.name, fontWeight = FontWeight.Bold, fontSize = 20.sp); Text(u.about.ifEmpty { "Ajoute une présentation" }, color = MaterialTheme.colorScheme.onSurfaceVariant) }
                    }
                    SECTIONS.drop(1).forEach { s -> Row(Modifier.fillMaxWidth().clickable { sect = s.key }.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                        Icon(s.icon, null, tint = MaterialTheme.colorScheme.primary); Column(Modifier.padding(start = 16.dp)) { Text(s.title, fontWeight = FontWeight.SemiBold); Text(s.sub, fontSize = 14.sp, color = MaterialTheme.colorScheme.onSurfaceVariant) }
                    } }
                }
                "me" -> Profile(hub)
                "safe" -> Privacy(hub)
                "dev" -> Devices(hub)
                "saved" -> Saved(hub)
                "adv" -> Advanced(hub)
            }
        }
    }
}

@Composable
private fun Profile(hub: Hub) {
    val u = hub.user(hub.me)
    var name by remember { mutableStateOf(u.name) }
    var about by remember { mutableStateOf(u.about) }
    var color by remember { mutableStateOf(u.color) }
    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Avatar(name.ifBlank { "?" }, color, 72)
        OutlinedTextField(name, { if (it.length <= 48) name = it }, Modifier.fillMaxWidth(), label = { Text("Nom affiché") }, singleLine = true)
        Text("Couleur", fontWeight = FontWeight.SemiBold)
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { (0..7).forEach { i -> FilterChip(color == i, { color = i }, { Avatar("", i, 18) }) } }
        Button({ hub.ask("rename", JSONObject().put("name", name.trim()).put("color", color)) { hub.note = it.optString("err").ifEmpty { "Profil enregistré" } } }, enabled = name.isNotBlank()) { Text("Enregistrer le nom") }
        OutlinedTextField(about, { if (it.length <= 140) about = it }, Modifier.fillMaxWidth(), label = { Text("Présentation") }, maxLines = 3)
        OutlinedButton({ hub.ask("about", JSONObject().put("text", about.trim())) { hub.note = it.optString("err").ifEmpty { "Présentation enregistrée" } } }) { Text("Enregistrer la présentation") }
    }
}

@Composable
private fun Privacy(hub: Hub) {
    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) { Text("Cacher ma présence", fontWeight = FontWeight.SemiBold); Text("Personne ne voit quand tu es en ligne. En retour, tu ne vois ni la présence des autres ni qui regarde tes statuts.", fontSize = 14.sp) }
            Switch(hub.hidden, { on -> hub.ask("hide", JSONObject().put("on", on)) })
        }
        HorizontalDivider()
        Text("Personnes bloquées", fontWeight = FontWeight.SemiBold)
        if (hub.blocked.isEmpty()) Text("Personne.", fontSize = 14.sp)
        hub.blocked.forEach { id -> val u = hub.user(id); Row(verticalAlignment = Alignment.CenterVertically) {
            Avatar(u.name, u.color, 32); Text(u.name, Modifier.weight(1f).padding(start = 10.dp))
            TextButton({ hub.ask("block", JSONObject().put("user", id).put("on", false)) }) { Text("Débloquer") }
        } }
        Text("Bloquer quelqu’un", fontWeight = FontWeight.SemiBold)
        hub.users.values.filter { it.id != hub.me && !it.gone && it.id !in hub.blocked }.sortedBy { it.name }.forEach { u -> Row(verticalAlignment = Alignment.CenterVertically) {
            Avatar(u.name, u.color, 32); Text(u.name, Modifier.weight(1f).padding(start = 10.dp))
            TextButton({ hub.ask("block", JSONObject().put("user", u.id).put("on", true)) { hub.note = it.optString("err").ifEmpty { "${u.name} est bloqué : ni messages, ni présence, ni statuts." } } }) { Text("Bloquer", color = MaterialTheme.colorScheme.error) }
        } }
    }
}

@Composable
private fun Devices(hub: Hub) {
    var list by remember { mutableStateOf<JSONArray?>(null) }
    fun load() = hub.ask("devices") { list = it.optJSONArray("list") ?: JSONArray() }
    LaunchedEffect(Unit) { load() }
    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Text("Si tu as perdu un appareil, déconnecte-le ici : il devra recevoir une nouvelle invitation.", fontSize = 14.sp)
        val l = list
        if (l == null) CircularProgressIndicator() else for (i in 0 until l.length()) { val d = l.getJSONObject(i); Row(verticalAlignment = Alignment.CenterVertically) {
            Icon(Icons.Default.Devices, null)
            Column(Modifier.weight(1f).padding(start = 12.dp)) { Text(d.optString("name"), fontWeight = FontWeight.SemiBold); Text(if (d.optBoolean("here")) "Cet appareil" else "Vu le " + day(d.optLong("seen")), fontSize = 13.sp) }
            if (!d.optBoolean("here")) TextButton({ hub.ask("device.off", JSONObject().put("device", d.getString("id"))) { hub.note = it.optString("err").ifEmpty { "Appareil déconnecté" }; load() } }) { Text("Déconnecter", color = MaterialTheme.colorScheme.error) }
        } }
        if ((list?.length() ?: 0) > 1) OutlinedButton({ hub.ask("devices.off") { hub.note = it.optString("err").ifEmpty { "Les autres appareils sont déconnectés" }; load() } }) { Text("Déconnecter tous les autres") }
    }
}

@Composable
private fun Saved(hub: Hub) {
    var list by remember { mutableStateOf<List<Msg>?>(null) }
    LaunchedEffect(hub.saved.size) { hub.ask("saved") { r -> val a = r.optJSONArray("msgs") ?: JSONArray(); list = List(a.length()) { parseMsg(a.getJSONObject(it)) } } }
    val l = list
    if (l == null) Box(Modifier.padding(16.dp)) { CircularProgressIndicator() }
    else if (l.isEmpty()) Text("Rien pour l’instant. Garde un message important avec « Enregistrer » dans son menu.", Modifier.padding(16.dp))
    else LazyColumn(Modifier.padding(horizontal = 12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) { items(l, key = { it.id }) { m ->
        Card(Modifier.fillMaxWidth()) { Column(Modifier.padding(12.dp)) {
            Text("${hub.user(m.from).name} · ${hub.convs[m.conv]?.let { hub.title(it) } ?: ""}", fontSize = 12.sp, color = MaterialTheme.colorScheme.primary)
            Text(hub.preview(m))
            TextButton({ hub.ask("save", JSONObject().put("msg", m.id).put("on", false)) }) { Text("Retirer") }
        } }
    } }
}

@Composable
private fun Advanced(hub: Hub) {
    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Text("Ce qui est protégé", fontWeight = FontWeight.SemiBold)
        Text("La liaison avec l’ordinateur qui héberge est chiffrée, et ce téléphone ne fait confiance qu’au certificat vérifié à l’entrée. Ta session est rangée chiffrée par le Keystore Android. Les messages sont chiffrés sur le disque de l’ordinateur. Les conversations secrètes sont chiffrées de bout en bout et liées à ce téléphone : même l’ordinateur qui héberge ne peut pas les lire.", fontSize = 14.sp)
        Text("Ordinateur qui héberge", fontWeight = FontWeight.SemiBold)
        Text(hub.keep.origin ?: "", fontSize = 14.sp)
        Text("Empreinte du certificat", fontWeight = FontWeight.SemiBold)
        Text(hub.keep.pin?.chunked(4)?.joinToString(" ") ?: "", fontFamily = FontFamily.Monospace, fontSize = 13.sp)
        Text("Notifications : ce téléphone reçoit les messages tant que DEVSKY est ouvert. Application fermée, rien n’arrive : il faudrait un serveur en ligne, et DEVSKY reste sur ton réseau.", fontSize = 14.sp)
        Text("Version ${BuildConfig.VERSION_NAME}", fontSize = 13.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
        OutlinedButton({ hub.logout() }, Modifier.fillMaxWidth()) { Text("Se déconnecter de ce téléphone", color = MaterialTheme.colorScheme.error) }
    }
}

fun day(t: Long): String = java.text.SimpleDateFormat("d MMMM 'à' HH:mm", java.util.Locale.FRANCE).format(java.util.Date(t))
