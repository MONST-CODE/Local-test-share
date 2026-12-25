// DEVSKY — MainActivity.kt — l'application Android : entrée, liste, conversation.
// Mêmes règles que l'interface web : aucun mot technique, une action principale
// par écran, zones tactiles d'au moins 48 dp, thème clair et sombre.
package cm.devsky.app

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.Send
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import kotlinx.coroutines.launch
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.google.mlkit.vision.codescanner.GmsBarcodeScanning
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private val Brown = Color(0xFF965936)
private val Light = lightColorScheme(primary = Brown, onPrimary = Color.White, background = Color(0xFFF3EFEC), surface = Color.White, primaryContainer = Color(0xFFF6DFD0), secondaryContainer = Color(0xFFF8E6DB))
private val Dark = darkColorScheme(primary = Color(0xFFD08A5B), onPrimary = Color(0xFF1C1210), background = Color(0xFF17100E), surface = Color(0xFF211815), primaryContainer = Color(0xFF4D3120), secondaryContainer = Color(0xFF3B281E))
private val Palette = listOf(0xFFC2185B, 0xFF7B1FA2, 0xFF303F9F, 0xFF0288D1, 0xFF00796B, 0xFF689F38, 0xFFF57C00, 0xFF5D4037).map { Color(it) }

class MainActivity : ComponentActivity() {
    private lateinit var hub: Hub
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        hub = Hub(applicationContext)
        val link = intent?.data?.toString()
        setContent { MaterialTheme(colorScheme = if (isSystemInDarkTheme()) Dark else Light) { Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) { Root(hub, link) } } }
    }
    override fun onStart() { super.onStart(); if (hub.keep.token != null) hub.start() }
    override fun onStop() { super.onStop(); hub.stop() } // pas de liaison permanente en arrière-plan : la batterie d'abord.
}

@Composable
fun Root(hub: Hub, link: String?) {
    var signed by remember { mutableStateOf(hub.keep.token != null) }
    LaunchedEffect(hub.signedOut) { if (hub.signedOut != null) signed = false }
    if (!signed) Join(hub, link) { signed = true; hub.signedOut = null; hub.start() } else Messenger(hub)
}

// ---- entrée : lien ou code QR, empreinte vérifiée, prénom ----------------------------
@Composable
fun Join(hub: Hub, link: String?, done: () -> Unit) {
    val ctx = LocalContext.current
    var invite by remember { mutableStateOf(link?.let { parseInvite(it) }) }
    var print by remember { mutableStateOf<String?>(null) }
    var trusted by remember { mutableStateOf(false) }
    var needName by remember { mutableStateOf(false) }
    var name by remember { mutableStateOf("") }
    var pasted by remember { mutableStateOf("") }
    var err by remember { mutableStateOf(hub.signedOut) }
    var busy by remember { mutableStateOf(false) }
    LaunchedEffect(invite) { val i = invite ?: return@LaunchedEffect; busy = true; hub.background { val p = probe(i.origin); android.os.Handler(android.os.Looper.getMainLooper()).post { print = p; busy = false; if (p == null) err = "Ordinateur introuvable. Connecte-toi au même Wi-Fi que lui, puis réessaie." } } }
    val enter = { withName: Boolean ->
        val i = invite!!; busy = true; err = null
        hub.background {
            val body = JSONObject().put("code", i.code); if (withName) body.put("name", name)
            val r = postJson(client(Pin(print)), i.origin, "/api/join", body)
            android.os.Handler(android.os.Looper.getMainLooper()).post {
                busy = false
                when { r.has("token") -> { hub.keep.origin = i.origin; hub.keep.pin = print; hub.keep.token = r.getString("token"); done() }
                    r.optString("need") == "name" -> needName = true
                    else -> err = r.optString("err", "Réessaie.") }
            }
        }
    }
    Column(Modifier.fillMaxSize().padding(24.dp).systemBarsPadding(), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Text("DEVSKY", fontWeight = FontWeight.Bold, fontSize = 22.sp, color = MaterialTheme.colorScheme.primary)
        when {
            invite == null -> {
                Text("Rejoins ton groupe", style = MaterialTheme.typography.headlineMedium)
                Text("Scanne le code QR affiché sur l’ordinateur qui héberge, ou colle le lien d’invitation. Ton téléphone doit être sur le même Wi-Fi.")
                Button({ GmsBarcodeScanning.getClient(ctx).startScan().addOnSuccessListener { b -> invite = parseInvite(b.rawValue ?: ""); if (invite == null) err = "Ce code QR n’est pas une invitation DEVSKY." } }, Modifier.fillMaxWidth().height(52.dp)) { Icon(Icons.Default.QrCodeScanner, null); Spacer(Modifier.width(8.dp)); Text("Scanner le code QR") }
                OutlinedTextField(pasted, { pasted = it }, Modifier.fillMaxWidth(), label = { Text("Ou colle le lien") }, singleLine = true)
                OutlinedButton({ invite = parseInvite(pasted); if (invite == null) err = "Ce lien n’est pas une invitation DEVSKY." }, Modifier.fillMaxWidth()) { Text("Continuer") }
            }
            print == null -> { if (busy) { CircularProgressIndicator(); Text("Recherche de l’ordinateur…") } else OutlinedButton({ invite = null; err = null }) { Text("Recommencer") } }
            !trusted -> {
                Text("Vérifie l’ordinateur", style = MaterialTheme.typography.headlineMedium)
                Text("Compare ces caractères avec l’« empreinte du certificat » affichée sous le code QR. S’ils sont identiques, personne ne s’est glissé entre ton téléphone et l’ordinateur.")
                Text(print!!.chunked(4).joinToString(" "), fontFamily = FontFamily.Monospace, fontSize = 15.sp, modifier = Modifier.background(MaterialTheme.colorScheme.secondaryContainer, RoundedCornerShape(12.dp)).padding(14.dp))
                Button({ trusted = true; enter(false) }, Modifier.fillMaxWidth().height(52.dp)) { Text("C’est la même") }
                OutlinedButton({ invite = null; print = null; err = "Empreinte différente : n’entre pas. Demande une nouvelle invitation." }, Modifier.fillMaxWidth()) { Text("Elle est différente") }
            }
            needName -> {
                Text("Bienvenue", style = MaterialTheme.typography.headlineMedium)
                Text("Choisis le nom que les autres verront. Pas de numéro ni de mot de passe.")
                OutlinedTextField(name, { if (it.length <= 48) name = it }, Modifier.fillMaxWidth(), label = { Text("Ton prénom ou ton surnom") }, singleLine = true)
                Button({ enter(true) }, Modifier.fillMaxWidth().height(52.dp), enabled = name.isNotBlank() && !busy) { Text("Continuer") }
            }
            else -> CircularProgressIndicator()
        }
        err?.let { Text(it, color = MaterialTheme.colorScheme.error) }
    }
}

// ---- messagerie ------------------------------------------------------------------------
/** Comme la page web : « Messages » et « Code », puis les Paramètres. Une conversation ouverte prend tout l'écran. */
@Composable
fun Messenger(hub: Hub) {
    var open by rememberSaveable { mutableStateOf(0L) }
    var tab by rememberSaveable { mutableStateOf("chat") }
    val snack = remember { SnackbarHostState() }
    LaunchedEffect(hub.note) { hub.note?.let { snack.showSnackbar(it); hub.note = null } }
    BackHandler(open != 0L || tab != "chat") { if (open != 0L) open = 0L else tab = "chat" }
    Scaffold(snackbarHost = { SnackbarHost(snack) }, bottomBar = {
        if (open == 0L) NavigationBar {
            val unread = hub.convs.values.sumOf { if (it.muted) 0 else it.unread }
            NavigationBarItem(tab == "chat", { tab = "chat" }, { BadgedBox({ if (unread > 0) Badge { Text(if (unread > 99) "99+" else "$unread") } }) { Icon(Icons.Default.ChatBubble, null) } }, label = { Text("Messages") })
            NavigationBarItem(tab == "code", { tab = "code" }, { Icon(Icons.Default.Code, null) }, label = { Text("Code") })
            NavigationBarItem(tab == "set", { tab = "set" }, { Icon(Icons.Default.Settings, null) }, label = { Text("Paramètres") })
        }
    }) { pad ->
        Box(Modifier.padding(bottom = if (open == 0L) pad.calculateBottomPadding() else 0.dp)) {
            when {
                open != 0L && hub.convs.containsKey(open) -> Chat(hub, hub.convs[open]!!) { open = 0L }
                tab == "code" -> CodeTab(hub) { open = it }
                tab == "set" -> SettingsTab(hub)
                else -> Chats(hub) { open = it }
            }
        }
    }
}

@Composable
fun Avatar(name: String, color: Int, size: Int = 46, online: Boolean = false) = Box {
    Box(Modifier.size(size.dp).clip(CircleShape).background(Palette[Math.floorMod(color, 8)]), contentAlignment = Alignment.Center) {
        Text(name.split(" ").filter { it.isNotEmpty() }.take(2).joinToString("") { it.take(1).uppercase() }, color = Color.White, fontWeight = FontWeight.SemiBold)
    }
    if (online) Box(Modifier.size(12.dp).align(Alignment.BottomEnd).clip(CircleShape).background(Color(0xFF1B7350)))
}

fun hour(t: Long) = SimpleDateFormat("HH:mm", Locale.FRANCE).format(Date(t))

@OptIn(ExperimentalMaterial3Api::class, androidx.compose.foundation.ExperimentalFoundationApi::class)
@Composable
fun Chats(hub: Hub, open: (Long) -> Unit) {
    var filter by remember { mutableStateOf("all") }
    var compose by remember { mutableStateOf(false) }
    var menu by remember { mutableStateOf<Conv?>(null) }
    Scaffold(topBar = { TopAppBar(title = { Text("DEVSKY", fontWeight = FontWeight.Bold) }) },
        floatingActionButton = { FloatingActionButton({ compose = true }) { Icon(Icons.Default.Edit, "Nouvelle conversation") } }) { pad ->
        Column(Modifier.padding(pad)) {
            if (!hub.online) Text("Pas de connexion. Tes messages partiront au retour.", Modifier.fillMaxWidth().background(MaterialTheme.colorScheme.secondaryContainer).padding(12.dp), fontSize = 14.sp)
            Stories(hub)
            val archived = hub.convs.values.count { it.archived }
            Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                listOf("all" to "Tout", "new" to "Non lus", "group" to "Groupes", "secret" to "Secrètes", "arch" to "Archives $archived")
                    .filter { (it.first != "arch" || archived > 0) && (it.first != "secret" || hub.convs.values.any { c -> c.secret }) }.forEach { (k, t) ->
                    FilterChip(filter == k, { filter = k }, { Text(t) })
                }
            }
            val list = hub.recent().filter { c -> val back = !c.archived || (c.unread > 0 && !c.muted)
                when (filter) { "arch" -> c.archived; "new" -> back && c.unread > 0; "group" -> back && c.group; "secret" -> back && c.secret; else -> back } }
            if (list.isEmpty()) Text("Personne pour l’instant.", Modifier.padding(24.dp), color = Color.Gray)
            LazyColumn {
                items(list, key = { it.id }) { c ->
                    val last = hub.thread(c.id).lastOrNull(); val o = if (c.group) null else hub.other(c)
                    Row(Modifier.fillMaxWidth().combinedClickable(onClick = { open(c.id) }, onLongClick = { menu = c }).padding(horizontal = 16.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                        Avatar(hub.title(c), if (c.group) (c.id % 8).toInt() else o!!.color, online = o != null && o.id in hub.present)
                        Column(Modifier.weight(1f).padding(start = 12.dp)) {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                if (c.secret) Icon(Icons.Default.Lock, "Conversation secrète", Modifier.size(16.dp), tint = Color(0xFF1B7350))
                                Text(hub.title(c), Modifier.weight(1f), fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                last?.let { Text(hour(it.at), fontSize = 12.sp, color = Color.Gray) }
                            }
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Text(if (hub.typing[c.id].orEmpty().isNotEmpty()) "écrit…" else last?.let { hub.preview(it) } ?: if (c.secret) "Conversation secrète" else "Dis bonjour", Modifier.weight(1f), color = Color.Gray, maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 14.sp)
                                if (c.muted) Icon(Icons.Default.NotificationsOff, "En silence", Modifier.size(16.dp), tint = Color.Gray)
                                if (c.pinned) Icon(Icons.Default.PushPin, "Épinglée", Modifier.size(16.dp), tint = Color.Gray)
                                if (c.unread > 0) Badge(containerColor = if (c.muted) Color.Gray else MaterialTheme.colorScheme.primary) { Text(if (c.unread > 99) "99+" else "${c.unread}") }
                            }
                        }
                    }
                }
            }
        }
    }
    menu?.let { c -> AlertDialog({ menu = null }, title = { Text(hub.title(c)) }, confirmButton = {}, dismissButton = { TextButton({ menu = null }) { Text("Fermer") } }, text = { Column {
        TextButton({ hub.ask("place", JSONObject().put("conv", c.id).put("pin", !c.pinned)); menu = null }) { Text(if (c.pinned) "Désépingler" else "Épingler en haut") }
        TextButton({ hub.ask("place", JSONObject().put("conv", c.id).put("archive", !c.archived)); menu = null }) { Text(if (c.archived) "Sortir des archives" else "Archiver") }
        TextButton({ hub.ask("mute", JSONObject().put("conv", c.id).put("on", !c.muted)); menu = null }) { Text(if (c.muted) "Réactiver les notifications" else "Mettre en silence") }
    } }) }
    if (compose) {
        val people = hub.users.values.filter { it.id != hub.me && !it.gone }.sortedBy { it.name }
        var secret by remember { mutableStateOf(false) }
        AlertDialog({ compose = false }, title = { Text(if (secret) "Conversation secrète" else "Nouvelle conversation") }, confirmButton = {}, dismissButton = { TextButton({ compose = false }) { Text("Fermer") } }, text = {
            Column {
                Row(verticalAlignment = Alignment.CenterVertically) { Switch(secret, { secret = it }); Spacer(Modifier.width(8.dp)); Text("Secrète : chiffrée de bout en bout, liée à ce téléphone", fontSize = 14.sp) }
                if (people.isEmpty()) Text("Il n’y a encore que toi ici.")
                LazyColumn(Modifier.heightIn(max = 360.dp)) { items(people, key = { it.id }) { u -> Row(Modifier.fillMaxWidth().clickable {
                    compose = false
                    if (secret) hub.openSecret(u.id) { id -> if (id != null) open(id) } else hub.ask("direct", JSONObject().put("user", u.id)) { r -> if (r.has("conv")) open(r.getLong("conv")) }
                }.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { Avatar(u.name, u.color, 36); Text(u.name, Modifier.padding(start = 12.dp)) } } }
            }
        })
    }
}

/** **gras**, __italique__, ~~barré~~, `code`, ||caché|| : jamais interprété autrement que comme du texte. */
fun styled(text: String, reveal: Boolean) = buildAnnotatedString {
    var at = 0
    for (m in Regex("""\*\*([^*\n]+?)\*\*|__([^_\n]+?)__|~~([^~\n]+?)~~|\|\|([^|\n]+?)\|\||`([^`\n]+?)`""").findAll(text)) {
        append(text.substring(at, m.range.first))
        val (b, i, s, sp, c) = m.destructured
        when {
            b.isNotEmpty() -> withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append(b) }
            i.isNotEmpty() -> withStyle(SpanStyle(fontStyle = FontStyle.Italic)) { append(i) }
            s.isNotEmpty() -> withStyle(SpanStyle(textDecoration = TextDecoration.LineThrough)) { append(s) }
            c.isNotEmpty() -> withStyle(SpanStyle(fontFamily = FontFamily.Monospace, background = Color(0x22000000))) { append(c) }
            else -> withStyle(if (reveal) SpanStyle() else SpanStyle(color = Color.Transparent, background = Color.Gray)) { append(sp) }
        }
        at = m.range.last + 1
    }
    append(text.substring(at))
}

@OptIn(ExperimentalMaterial3Api::class, androidx.compose.foundation.ExperimentalFoundationApi::class)
@Composable
fun Chat(hub: Hub, c: Conv, back: () -> Unit) {
    val ctx = LocalContext.current
    var text by rememberSaveable(c.id) { mutableStateOf("") }
    var reply by remember { mutableStateOf<Msg?>(null) }
    var acting by remember { mutableStateOf<Msg?>(null) }
    var info by remember { mutableStateOf<String?>(null) }
    val thread = hub.thread(c.id); val state = rememberLazyListState(); val scope = rememberCoroutineScope()
    var typed by remember { mutableStateOf(0L) }
    LaunchedEffect(thread.size) { if (thread.isNotEmpty()) state.animateScrollToItem(thread.size - 1); hub.markRead(c.id) }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri: Uri? ->
        uri ?: return@rememberLauncherForActivityResult
        val cr = ctx.contentResolver; val mime = cr.getType(uri) ?: "application/octet-stream"
        val name = cr.query(uri, null, null, null, null)?.use { cur -> if (cur.moveToFirst()) cur.getString(cur.getColumnIndexOrThrow(android.provider.OpenableColumns.DISPLAY_NAME)) else null } ?: "fichier"
        hub.background {
            // Lu en mémoire : au-delà de 200 Mo, mieux vaut passer par l'ordinateur.
            val size = cr.query(uri, null, null, null, null)?.use { cur -> if (cur.moveToFirst()) cur.getLong(cur.getColumnIndexOrThrow(android.provider.OpenableColumns.SIZE)) else -1L } ?: -1L
            val data = if (size in 0..200_000_000) runCatching { cr.openInputStream(uri)!!.use { it.readBytes() } }.getOrNull() else null
            android.os.Handler(android.os.Looper.getMainLooper()).post {
                if (data == null) info = "Fichier trop lourd pour ce téléphone (200 Mo au plus). Envoie-le depuis un ordinateur."
                else { info = "Envoi de $name…"; hub.attach(c.id, name, mime, data) { e -> info = e ?: "$name est envoyé." } }
            }
        }
    }
    val mine = c.members.firstOrNull { it.id == hub.me }
    val gate = if (c.secret) hub.secretState(c) else if (c.locked && mine?.admin != true) "locked" else "ok"
    Scaffold(topBar = { TopAppBar(navigationIcon = { IconButton(back) { Icon(Icons.AutoMirrored.Filled.ArrowBack, "Retour") } },
        title = { Column { Row(verticalAlignment = Alignment.CenterVertically) { if (c.secret) Icon(Icons.Default.Lock, null, Modifier.size(16.dp), tint = Color(0xFF1B7350)); Text(hub.title(c), maxLines = 1, overflow = TextOverflow.Ellipsis) }
            Text(if (hub.typing[c.id].orEmpty().isNotEmpty()) hub.typing[c.id]!!.joinToString(", ") { hub.user(it).name } + " écrit…" else if (c.group) "${c.members.size} membres" else if (hub.other(c).id in hub.present) "En ligne" else "Hors ligne", fontSize = 12.sp, color = Color.Gray) } },
        actions = { if (c.secret) IconButton({ val (e, code) = hub.secret.print(c); info = "Empreinte du chiffrement :\n$e\n$code\nComparez-la sur vos deux appareils." }) { Icon(Icons.Default.VerifiedUser, "Vérifier le chiffrement") } }) },
        bottomBar = {
            Column(Modifier.navigationBarsPadding().imePadding()) {
                info?.let { Text(it, Modifier.fillMaxWidth().clickable { info = null }.background(MaterialTheme.colorScheme.secondaryContainer).padding(12.dp), fontSize = 14.sp) }
                if (gate != "ok") Row(Modifier.fillMaxWidth().background(MaterialTheme.colorScheme.secondaryContainer).padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(when (gate) { "locked" -> "Groupe d’annonces : seuls les administrateurs écrivent."; "wait" -> "En attente : ${hub.other(c).name} doit ouvrir la conversation secrète sur son appareil."
                        "elsewhere" -> "Cette conversation secrète est liée à un autre de tes appareils."; else -> "${hub.other(c).name} te propose une conversation secrète, liée à ce téléphone seulement." }, Modifier.weight(1f))
                    if (gate == "invite") Button({ hub.acceptSecret(c) }) { Text("Ouvrir ici") }
                } else {
                    reply?.let { r -> Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically) { Text("Répondre à ${hub.user(r.from).name} : ${hub.preview(r)}", Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 13.sp); IconButton({ reply = null }) { Icon(Icons.Default.Close, "Annuler") } } }
                    Row(Modifier.fillMaxWidth().padding(8.dp), verticalAlignment = Alignment.Bottom) {
                        IconButton({ pick.launch("*/*") }) { Icon(Icons.Default.AttachFile, "Joindre") }
                        OutlinedTextField(text, { if (it.length <= 8000) { text = it; val now = System.currentTimeMillis(); if (now - typed > 3000 && !c.secret) { typed = now; hub.ask("typing", JSONObject().put("conv", c.id)) } } }, Modifier.weight(1f), placeholder = { Text("Écrire un message") }, maxLines = 6, shape = RoundedCornerShape(22.dp))
                        IconButton({ if (text.isNotBlank()) { hub.send(c.id, text, reply?.id ?: 0); text = ""; reply = null } }) { Icon(Icons.AutoMirrored.Filled.Send, "Envoyer", tint = MaterialTheme.colorScheme.primary) }
                    }
                }
            }
        }) { pad ->
        Column(Modifier.padding(pad)) {
            c.pins.lastOrNull()?.let { id -> Row(Modifier.fillMaxWidth().clickable { val i = thread.indexOfFirst { it.id == id }; if (i >= 0) scope.launch { state.animateScrollToItem(i) } }.background(MaterialTheme.colorScheme.surface).padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Default.PushPin, null, Modifier.size(18.dp), tint = MaterialTheme.colorScheme.primary); Spacer(Modifier.width(8.dp))
                Text(hub.msgs[id]?.let { hub.preview(it) } ?: "Message épinglé", maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 14.sp)
            } }
            LazyColumn(Modifier.fillMaxSize().padding(horizontal = 10.dp), state = state, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                items(thread, key = { it.id }) { raw -> Bubble(hub, c, hub.view(raw), { acting = it }) }
                items(hub.queue.filter { it.conv == c.id }, key = { it.cid }) { q -> Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                    Text(if (q.sealed) "🔒 Message chiffré, en attente" else q.text, Modifier.background(MaterialTheme.colorScheme.primaryContainer, RoundedCornerShape(16.dp)).padding(10.dp))
                    Icon(if (q.err != null) Icons.Default.ErrorOutline else Icons.Default.Schedule, q.err ?: "En attente", Modifier.size(16.dp))
                } }
            }
        }
    }
    acting?.let { m -> AlertDialog({ acting = null }, confirmButton = {}, dismissButton = { TextButton({ acting = null }) { Text("Fermer") } }, text = { Column {
        Row { listOf("👍", "❤️", "😂", "😮", "😢", "🙏").forEach { e -> TextButton({ hub.react(m, e); acting = null }) { Text(e, fontSize = 22.sp) } } }
        TextButton({ reply = m; acting = null }) { Text("Répondre") }
        if (!c.group || mine?.admin == true) TextButton({ hub.ask("pin", JSONObject().put("msg", m.id).put("on", m.id !in c.pins)); acting = null }) { Text(if (m.id in c.pins) "Détacher" else "Épingler") }
        TextButton({ hub.ask("save", JSONObject().put("msg", m.id).put("on", m.id !in hub.saved)); acting = null }) { Text(if (m.id in hub.saved) "Retirer des messages enregistrés" else "Enregistrer") }
        if (m.kind == "file") TextButton({ acting = null; hub.background { val ok = runCatching { val data = hub.fetch(m); val f = java.io.File(ctx.cacheDir, m.file!!.name.replace('/', '_')).apply { writeBytes(data) }
            val uri = androidx.core.content.FileProvider.getUriForFile(ctx, ctx.packageName + ".files", f)
            ctx.startActivity(Intent.createChooser(Intent(Intent.ACTION_VIEW).setDataAndType(uri, m.file.mime).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_ACTIVITY_NEW_TASK), "Ouvrir").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }.isSuccess
            if (!ok) android.os.Handler(android.os.Looper.getMainLooper()).post { info = "Fichier indisponible." } } }) { Text("Ouvrir le fichier") }
        if (m.from == hub.me || mine?.admin == true) TextButton({ hub.ask("delete", JSONObject().put("msg", m.id)); acting = null }) { Text("Supprimer pour tout le monde", color = MaterialTheme.colorScheme.error) }
    } }) }
}

@OptIn(ExperimentalMaterial3Api::class, androidx.compose.foundation.ExperimentalFoundationApi::class)
@Composable
fun Bubble(hub: Hub, c: Conv, m: Msg, act: (Msg) -> Unit) {
    if (m.kind == "info" || m.kind == "call") { Text(if (m.kind == "call") "Appel de ${hub.user(m.from).name}" else m.text, Modifier.fillMaxWidth().padding(6.dp), color = Color.Gray, fontSize = 13.sp, textAlign = androidx.compose.ui.text.style.TextAlign.Center); return }
    val mine = m.from == hub.me; var reveal by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth(), horizontalArrangement = if (mine) Arrangement.End else Arrangement.Start) {
        Column(Modifier.widthIn(max = 300.dp).clip(RoundedCornerShape(16.dp)).background(if (mine) MaterialTheme.colorScheme.primaryContainer else MaterialTheme.colorScheme.surface)
            .combinedClickable(onClick = { reveal = true }, onLongClick = { if (!m.del) act(m) }).padding(horizontal = 12.dp, vertical = 8.dp)) {
            if (c.group && !mine) Text(hub.user(m.from).name, fontWeight = FontWeight.SemiBold, fontSize = 13.sp, color = Palette[Math.floorMod(hub.user(m.from).color, 8)])
            if (m.meta.optString("status").isNotEmpty()) Text("Réponse au statut : " + m.meta.optString("status"), fontSize = 12.sp, fontStyle = FontStyle.Italic, color = MaterialTheme.colorScheme.primary)
            if (m.meta.optLong("fwd") != 0L) Text("Transféré de ${hub.user(m.meta.optLong("fwd")).name}", fontSize = 12.sp, fontStyle = FontStyle.Italic, color = MaterialTheme.colorScheme.primary)
            if (m.reply != 0L) hub.msgs[m.reply]?.let { q -> Text("${hub.user(q.from).name} : ${hub.preview(q)}", Modifier.background(Color(0x14000000), RoundedCornerShape(8.dp)).padding(6.dp), fontSize = 13.sp, maxLines = 2) }
            when {
                m.del -> Text("Message supprimé", color = Color.Gray, fontStyle = FontStyle.Italic)
                m.kind == "code" -> Text(m.text, fontFamily = FontFamily.Monospace, fontSize = 13.sp, color = Color(0xFFF5E9DC), modifier = Modifier.background(Color(0xFF1B1310), RoundedCornerShape(10.dp)).padding(10.dp))
                m.kind == "file" -> { Row(verticalAlignment = Alignment.CenterVertically) { Icon(if (c.secret) Icons.Default.Lock else Icons.Default.Description, null); Spacer(Modifier.width(8.dp)); Text(m.file?.name ?: "Fichier", fontWeight = FontWeight.SemiBold) }; if (m.text.isNotEmpty()) Text(styled(m.text, reveal)) }
                m.kind == "poll" -> Poll(hub, m)
                m.kind == "share" -> Text("Application partagée : ${m.text}\n" + if (m.meta.optBoolean("on")) "En direct, à essayer dans l’onglet Code" else "Partage terminé", fontWeight = FontWeight.SemiBold)
                m.kind == "feedback" -> Text("Retour : ${m.text}")
                else -> Text(styled(m.text, reveal), color = if (m.locked) Color.Gray else Color.Unspecified)
            }
            Row(Modifier.align(Alignment.End), verticalAlignment = Alignment.CenterVertically) {
                if (m.id in c.pins) Icon(Icons.Default.PushPin, "Épinglé", Modifier.size(12.dp), tint = Color.Gray)
                if (m.ttl > 0) Icon(Icons.Default.Timer, "Éphémère", Modifier.size(12.dp), tint = Color.Gray)
                Text((if (m.edited) "modifié " else "") + hour(m.at), fontSize = 11.sp, color = Color.Gray)
                if (mine && !m.del) { val seen = c.members.filter { it.id != hub.me }.let { o -> o.isNotEmpty() && o.all { it.read >= m.id } }; Icon(if (seen) Icons.Default.DoneAll else Icons.Default.Done, if (seen) "lu" else "envoyé", Modifier.size(14.dp), tint = Color.Gray) }
            }
            if (m.react.isNotEmpty()) Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) { m.react.forEach { (e, who) -> FilterChip(hub.me in who, { hub.react(m, e) }, { Text("$e ${who.size}") }) } }
        }
    }
}

@Composable
fun Poll(hub: Hub, m: Msg) {
    val opts = m.meta.optJSONArray("options"); val closed = m.meta.optInt("closed") != 0
    val total = m.votes.values.flatten().toSet().size; val voted = m.votes.values.any { hub.me in it }
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text(m.text, fontWeight = FontWeight.SemiBold)
        Text((if (closed) "Sondage clos" else if (m.meta.optInt("multi") != 0) "Plusieurs réponses possibles" else "Une seule réponse") + " · $total votant" + if (total > 1) "s" else "", fontSize = 12.sp, color = Color.Gray)
        for (i in 0 until (opts?.length() ?: 0)) {
            val n = m.votes[i]?.size ?: 0; val pct = if (total > 0) n * 100 / total else 0
            OutlinedButton({ hub.vote(m, i) }, Modifier.fillMaxWidth(), enabled = !closed) {
                Text(opts!!.getString(i), Modifier.weight(1f)); if (voted || closed) Text("$pct %")
            }
        }
        if (m.from == hub.me && !closed) TextButton({ hub.ask("poll.close", JSONObject().put("msg", m.id)) }) { Text("Clore le sondage") }
    }
}
