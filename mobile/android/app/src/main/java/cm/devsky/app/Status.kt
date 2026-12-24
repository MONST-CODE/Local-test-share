// DEVSKY — Status.kt — statuts de 24 heures, comme web/status.js : regarder (suite
// des statuts d'une personne puis de la suivante), répondre, publier un texte sur
// fond de couleur ou une photo, la cacher à certaines personnes.
package cm.devsky.app

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Send
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import kotlinx.coroutines.delay
import java.io.ByteArrayOutputStream

/** Les huit fonds de web/app.css (.c0 à .c7), avec leurs noms. */
val StatusColors = listOf(0xFFA4552B, 0xFF7A4A8C, 0xFF1F6F78, 0xFF3F6B38, 0xFF8A3B4C, 0xFF4A5A8C, 0xFF80641A, 0xFF5E534D).map { Color(it) }
val StatusNames = listOf("Cuivre", "Violet", "Bleu vert", "Vert", "Grenat", "Bleu", "Ocre", "Brun")

@Composable
fun Stories(hub: Hub) {
    var watching by remember { mutableStateOf<Long?>(null) }
    var making by remember { mutableStateOf(false) }
    val order = hub.stories(); val mine = hub.statusOf(hub.me); val me = hub.user(hub.me)
    Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp, vertical = 8.dp), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        Column(Modifier.width(64.dp).clickable { if (mine.isEmpty()) making = true else watching = hub.me }, horizontalAlignment = Alignment.CenterHorizontally) {
            Box {
                Box(Modifier.border(BorderStroke(2.dp, if (mine.isEmpty()) Color.Transparent else Color.Gray), CircleShape).padding(3.dp)) { Avatar(me.name, me.color, 50) }
                Box(Modifier.align(Alignment.BottomEnd).size(20.dp).clip(CircleShape).background(MaterialTheme.colorScheme.primary).clickable { making = true }, contentAlignment = Alignment.Center) {
                    Icon(Icons.Default.Add, "Nouveau statut", Modifier.size(14.dp), tint = MaterialTheme.colorScheme.onPrimary)
                }
            }
            Text("Mon statut", fontSize = 12.sp, maxLines = 1)
        }
        order.forEach { id ->
            val u = hub.user(id); val fresh = hub.statusOf(id).any { !it.seen }
            Column(Modifier.width(64.dp).clickable { watching = id }, horizontalAlignment = Alignment.CenterHorizontally) {
                Box(Modifier.border(BorderStroke(2.dp, if (fresh) MaterialTheme.colorScheme.primary else Color.Gray.copy(alpha = 0.5f)), CircleShape).padding(3.dp)) { Avatar(u.name, u.color, 50) }
                Text(u.name, fontSize = 12.sp, maxLines = 1, fontWeight = if (fresh) FontWeight.SemiBold else FontWeight.Normal)
            }
        }
    }
    watching?.let { who -> StatusViewer(hub, if (who == hub.me) listOf(hub.me) else order, who) { watching = null } }
    if (making) StatusComposer(hub) { making = false }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun StatusViewer(hub: Hub, order: List<Long>, first: Long, close: () -> Unit) {
    var turn by remember { mutableStateOf(order.indexOf(first).coerceAtLeast(0)) }
    var list by remember { mutableStateOf(hub.statusOf(order.getOrElse(turn) { first })) }
    var at by remember { mutableStateOf(list.indexOfFirst { !it.seen }.coerceAtLeast(0)) }
    var spent by remember { mutableStateOf(0L) }
    var hold by remember { mutableStateOf(false) }
    var reply by remember { mutableStateOf("") }
    var photo by remember { mutableStateOf<androidx.compose.ui.graphics.ImageBitmap?>(null) }
    var views by remember { mutableStateOf(false) }
    val s = list.getOrNull(at)
    fun step(n: Int) {
        if (at + n in list.indices) { at += n; spent = 0; return }
        var t = turn + n
        while (t in order.indices && hub.statusOf(order[t]).isEmpty()) t += n
        if (t !in order.indices) { if (n > 0) close() else spent = 0; return }
        turn = t; list = hub.statusOf(order[t]); at = if (n > 0) list.indexOfFirst { !it.seen }.coerceAtLeast(0) else list.size - 1; spent = 0
    }
    if (s == null) { LaunchedEffect(Unit) { close() }; return }
    val mine = s.user == hub.me; val u = hub.user(s.user)
    LaunchedEffect(s.id) {
        hub.seeStatus(s); photo = null
        if (s.file != null) hub.background { val b = runCatching { hub.link!!.download(s.file.id) }.getOrNull()
            val img = b?.let { BitmapFactory.decodeByteArray(it, 0, it.size)?.asImageBitmap() }
            android.os.Handler(android.os.Looper.getMainLooper()).post { photo = img } }
    }
    val total = if (s.file != null) 6000L else minOf(12000L, 4000L + s.text.length * 45L)
    LaunchedEffect(s.id, hold, views, photo) {
        while (!hold && !views && (s.file == null || photo != null)) { delay(50); spent += 50; if (spent >= total) { step(1); break } }
    }
    Dialog(close, DialogProperties(usePlatformDefaultWidth = false)) {
        Column(Modifier.fillMaxSize().background(Color.Black).systemBarsPadding().imePadding()) {
            Row(Modifier.fillMaxWidth().padding(8.dp), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                list.forEachIndexed { i, _ -> LinearProgressIndicator({ if (i < at) 1f else if (i == at) (spent.toFloat() / total).coerceIn(0f, 1f) else 0f }, Modifier.weight(1f).height(3.dp), color = Color.White, trackColor = Color.White.copy(alpha = 0.3f)) }
            }
            Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                Avatar(u.name, u.color, 36)
                Column(Modifier.weight(1f).padding(start = 10.dp)) { Text(if (mine) "Mon statut" else u.name, color = Color.White, fontWeight = FontWeight.SemiBold); Text("${hour(s.at)}, ${at + 1} sur ${list.size}", color = Color.White.copy(alpha = 0.7f), fontSize = 12.sp) }
                IconButton(close) { Icon(Icons.Default.Close, "Fermer", tint = Color.White) }
            }
            // Toucher à gauche : revenir ; ailleurs : avancer. Garder le doigt posé met en pause.
            Box(Modifier.weight(1f).fillMaxWidth().background(if (s.file != null) Color.Black else StatusColors[Math.floorMod(s.color, 8)])
                .pointerInput(s.id) { detectTapGestures(onPress = { hold = true; tryAwaitRelease(); hold = false }, onTap = { o -> step(if (o.x < size.width / 3f) -1 else 1) }) },
                contentAlignment = Alignment.Center) {
                if (s.file != null) {
                    photo?.let { Image(it, s.text.ifEmpty { "Photo de " + if (mine) "mon statut" else u.name }, Modifier.fillMaxSize(), contentScale = ContentScale.Fit) } ?: CircularProgressIndicator(color = Color.White)
                    if (s.text.isNotEmpty()) Text(s.text, Modifier.align(Alignment.BottomCenter).fillMaxWidth().background(Color.Black.copy(alpha = 0.5f)).padding(12.dp), color = Color.White, textAlign = TextAlign.Center)
                } else Text(s.text, Modifier.padding(28.dp), color = Color.White, fontSize = if (s.text.length > 140) 20.sp else 28.sp, textAlign = TextAlign.Center, fontWeight = FontWeight.Medium)
            }
            if (mine) Row(Modifier.fillMaxWidth().padding(12.dp), horizontalArrangement = Arrangement.SpaceBetween) {
                val n = s.views?.size ?: 0
                TextButton({ views = true }) { Text(if (s.views == null) "Vues masquées" else if (n > 0) "Vu par $n ${if (n > 1) "personnes" else "personne"}" else "Pas encore vu", color = Color.White) }
                TextButton({ hub.ask("status.delete", org.json.JSONObject().put("status", s.id)) { r -> if (!r.has("err")) { hub.statuses.remove(s.id); hub.note = "Statut supprimé"; list = hub.statusOf(s.user); if (list.isEmpty()) close() else at = minOf(at, list.size - 1) } } }) { Text("Supprimer", color = Color(0xFFFF8A80)) }
            } else Row(Modifier.fillMaxWidth().padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                OutlinedTextField(reply, { if (it.length <= 2000) { reply = it; hold = it.isNotEmpty() } }, Modifier.weight(1f), placeholder = { Text("Répondre à ${u.name}") }, singleLine = true,
                    colors = OutlinedTextFieldDefaults.colors(focusedTextColor = Color.White, unfocusedTextColor = Color.White))
                IconButton({ if (reply.isNotBlank()) { hub.replyStatus(s, reply.trim()); reply = ""; hold = false } }) { Icon(Icons.AutoMirrored.Filled.Send, "Envoyer", tint = Color.White) }
            }
        }
    }
    if (views) AlertDialog({ views = false }, confirmButton = { TextButton({ views = false }) { Text("Fermer") } }, title = { Text(if (s.views != null) "Vu par" else "Vues masquées") }, text = {
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            when {
                s.views == null -> Text("Tu caches ta présence, donc tu ne vois pas qui regarde tes statuts. Ce choix se change dans Confidentialité.")
                s.views.isEmpty() -> Text("Personne ne l’a encore ouvert.")
                else -> { s.views.forEach { (who, t) -> Row(verticalAlignment = Alignment.CenterVertically) { Avatar(hub.user(who).name, hub.user(who).color, 30); Text(hub.user(who).name, Modifier.weight(1f).padding(start = 10.dp)); Text(hour(t), fontSize = 12.sp) } }
                    Text("Une personne qui cache sa présence n’apparaît pas ici.", fontSize = 13.sp) }
            }
            if (s.except > 0) Text("Caché à ${s.except} ${if (s.except > 1) "personnes" else "personne"}.", fontSize = 13.sp)
        }
    })
}

/** Réduit une photo comme la page web (1440 px au plus) : un statut se charge vite, même en Wi-Fi faible. */
fun shrink(data: ByteArray, max: Int = 1440): ByteArray? {
    val b = BitmapFactory.decodeByteArray(data, 0, data.size) ?: return null
    val k = minOf(1f, max.toFloat() / maxOf(b.width, b.height))
    val small = if (k < 1f) Bitmap.createScaledBitmap(b, (b.width * k).toInt(), (b.height * k).toInt(), true) else b
    return ByteArrayOutputStream().also { small.compress(Bitmap.CompressFormat.JPEG, 72, it) }.toByteArray()
}

@Composable
fun StatusComposer(hub: Hub, close: () -> Unit) {
    val ctx = LocalContext.current
    val prefs = remember { ctx.getSharedPreferences("devsky", android.content.Context.MODE_PRIVATE) }
    var color by remember { mutableStateOf(prefs.getInt("stcolor", 0)) }
    var text by remember { mutableStateOf("") }
    var photo by remember { mutableStateOf<ByteArray?>(null) }
    var err by remember { mutableStateOf<String?>(null) }
    var busy by remember { mutableStateOf(false) }
    val cid = remember { uid() }
    val hidden = remember { mutableStateListOf<Long>().apply { addAll(prefs.getString("sthide", "")!!.split(',').mapNotNull { it.toLongOrNull() }) } }
    val others = hub.users.values.filter { it.id != hub.me && !it.gone }.sortedBy { it.name }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri: Uri? ->
        uri ?: return@rememberLauncherForActivityResult
        hub.background { val small = runCatching { ctx.contentResolver.openInputStream(uri)!!.use { shrink(it.readBytes()) } }.getOrNull()
            android.os.Handler(android.os.Looper.getMainLooper()).post { if (small == null) err = "Cette image est illisible." else photo = small } }
    }
    AlertDialog(close, title = { Text("Nouveau statut") }, dismissButton = { TextButton(close) { Text("Annuler") } }, confirmButton = {
        Button({
            if (photo == null && text.isBlank()) { err = "Écris quelque chose ou choisis une photo."; return@Button }
            busy = true; err = null
            hub.postStatus(cid, text, color, photo?.let { "image/jpeg" to it }, hidden.filter { h -> others.any { it.id == h } }) { e ->
                busy = false
                if (e != null) err = e else { prefs.edit().putInt("stcolor", color).putString("sthide", hidden.joinToString(",")).apply(); hub.note = "Statut publié pour 24 heures"; close() }
            }
        }, enabled = !busy) { Text(if (photo != null) "Publier, ${photo!!.size / 1024} Ko" else "Publier") }
    }, text = {
        Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Box(Modifier.fillMaxWidth().heightIn(min = 140.dp).clip(MaterialTheme.shapes.medium).background(if (photo != null) Color.Black else StatusColors[color]), contentAlignment = Alignment.Center) {
                photo?.let { p -> BitmapFactory.decodeByteArray(p, 0, p.size)?.let { Image(it.asImageBitmap(), "Aperçu", Modifier.fillMaxWidth().heightIn(max = 220.dp), contentScale = ContentScale.Fit) } }
                if (photo == null) TextField(text, { if (it.length <= 480) { text = it; err = null } }, Modifier.fillMaxWidth(), placeholder = { Text("Quoi de neuf ?", color = Color.White.copy(alpha = 0.7f)) },
                    colors = TextFieldDefaults.colors(focusedContainerColor = Color.Transparent, unfocusedContainerColor = Color.Transparent, focusedTextColor = Color.White, unfocusedTextColor = Color.White))
            }
            if (photo != null) OutlinedTextField(text, { if (it.length <= 480) text = it }, Modifier.fillMaxWidth(), label = { Text("Ajouter une légende") })
            else Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                StatusColors.forEachIndexed { i, c -> Box(Modifier.size(30.dp).clip(CircleShape).background(c).border(if (i == color) 3.dp else 0.dp, MaterialTheme.colorScheme.onSurface, CircleShape)
                    .clickable(onClickLabel = StatusNames[i]) { color = i }) }
            }
            OutlinedButton({ if (photo != null) photo = null else pick.launch("image/*") }) { Text(if (photo != null) "Retirer la photo" else "Photo") }
            if (others.isNotEmpty()) {
                val n = others.count { it.id in hidden }
                Text(if (n > 0) "Caché à $n ${if (n > 1) "personnes" else "personne"}" else "Visible par tout le groupe", fontWeight = FontWeight.SemiBold)
                Text("Décoche les personnes qui ne doivent pas le voir. Elles ne seront pas prévenues.", fontSize = 13.sp)
                others.forEach { u -> Row(Modifier.fillMaxWidth().clickable { if (u.id in hidden) hidden.remove(u.id) else hidden.add(u.id) }, verticalAlignment = Alignment.CenterVertically) {
                    Checkbox(u.id !in hidden, { on -> if (on) hidden.remove(u.id) else hidden.add(u.id) }); Avatar(u.name, u.color, 28); Text(u.name, Modifier.padding(start = 8.dp))
                } }
            }
            err?.let { Text(it, color = MaterialTheme.colorScheme.error) }
        }
    })
}
