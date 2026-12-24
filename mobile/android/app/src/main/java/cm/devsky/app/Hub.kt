// DEVSKY — Hub.kt — l'état de la messagerie sur le téléphone, tenu à jour par
// les événements du nœud (« hello », « sync », « online », « typing »…). Même
// protocole que l'interface web : un identifiant par envoi (pas de doublon après
// une coupure), « tout depuis rev N » au retour, file d'attente hors réseau.
package cm.devsky.app

import android.content.Context
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.json.JSONArray
import org.json.JSONObject
import java.security.SecureRandom
import java.util.concurrent.Executors

data class User(val id: Long, val name: String, val color: Int, val about: String = "", val gone: Boolean = false, val owner: Boolean = false)
data class Member(val id: Long, val read: Long, val admin: Boolean, val key: String?, val dev: String?)
data class Conv(
    val id: Long, val group: Boolean, val title: String, val members: List<Member>, val unread: Int, val muted: Boolean,
    val secret: Boolean, val locked: Boolean, val pins: List<Long>, val pinned: Boolean, val archived: Boolean, val ttl: Long, val about: String,
)
data class FileRef(val id: Long, val name: String, val mime: String, val size: Long, val nonce: String? = null)
data class Msg(
    val id: Long, val conv: Long, val from: Long, val at: Long, val rev: Long, val kind: String, val text: String, val del: Boolean,
    val reply: Long, val edited: Boolean, val meta: JSONObject, val file: FileRef?, val react: Map<String, List<Long>>, val votes: Map<Int, List<Long>>, val ttl: Long,
    val locked: Boolean = false, // conversation secrète : pas (encore) déchiffré sur cet appareil.
)
/** Statut de 24 heures. `until` : heure locale de fin, calculée avec `left` (l'horloge du téléphone peut être fausse). */
data class Status(val id: Long, val user: Long, val color: Int, val at: Long, val until: Long, val text: String, val file: FileRef?, val seen: Boolean, val except: Int, val views: List<Pair<Long, Long>>?)
data class Call(val conv: Long, val peers: List<Long>)
data class Pending(val cid: String, val conv: Long, val kind: String, val text: String, val reply: Long, val meta: JSONObject?, var err: String? = null, val sealed: Boolean = false)

private fun JSONArray?.longs(): List<Long> = if (this == null) emptyList() else List(length()) { getLong(it) }
private fun JSONObject.lists(): Map<String, List<Long>> = keys().asSequence().associateWith { optJSONArray(it).longs() }
fun uid(): String = ByteArray(12).also { SecureRandom().nextBytes(it) }.hex()

fun parseUser(j: JSONObject) = User(j.getLong("id"), j.optString("name"), j.optInt("color"), j.optString("about"), j.optBoolean("gone"), j.optBoolean("owner"))
fun parseConv(j: JSONObject): Conv {
    val ms = j.optJSONArray("members") ?: JSONArray()
    return Conv(j.getLong("id"), j.optBoolean("group"), j.optString("title"),
        List(ms.length()) { ms.getJSONObject(it).let { m -> Member(m.getLong("id"), m.optLong("read"), m.optBoolean("admin"), m.optString("key").ifEmpty { null }, m.optString("dev").ifEmpty { null }) } },
        j.optInt("unread"), j.optBoolean("muted"), j.optBoolean("secret"), j.optBoolean("locked"), j.optJSONArray("pins").longs(),
        j.optBoolean("pinned"), j.optBoolean("archived"), j.optLong("ttl"), j.optString("about"))
}
fun parseMsg(j: JSONObject): Msg {
    val f = j.optJSONObject("file")
    return Msg(j.getLong("id"), j.getLong("conv"), j.optLong("from"), j.optLong("at"), j.optLong("rev"), j.optString("kind", "text"), j.optString("text"), j.optBoolean("del"),
        j.optLong("reply"), j.has("edited"), j.optJSONObject("meta") ?: JSONObject(),
        f?.let { FileRef(it.getLong("id"), it.optString("name"), it.optString("mime"), it.optLong("size")) },
        j.optJSONObject("react")?.lists() ?: emptyMap(),
        j.optJSONObject("votes")?.lists()?.mapKeys { it.key.toInt() } ?: emptyMap(), j.optLong("ttl"))
}

class Hub(context: Context) {
    val keep = Keep(context)
    val secret = Secret(context)
    private val io = Executors.newCachedThreadPool()
    private val main = android.os.Handler(android.os.Looper.getMainLooper())
    var link: Link? = null; private set

    var me by mutableStateOf(0L); private set
    var device by mutableStateOf(""); private set
    var owner by mutableStateOf(false); private set
    var online by mutableStateOf(false); private set
    var signedOut by mutableStateOf<String?>(null)
    var hidden by mutableStateOf(false); private set
    var note by mutableStateOf<String?>(null) // message bref, comme les « toasts » de la page web.
    val statuses = mutableStateMapOf<Long, Status>()
    val calls = mutableStateMapOf<Long, Call>()
    val blocked = mutableStateListOf<Long>()
    val users = mutableStateMapOf<Long, User>()
    val convs = mutableStateMapOf<Long, Conv>()
    val msgs = mutableStateMapOf<Long, Msg>()
    val present = mutableStateListOf<Long>()
    val typing = mutableStateMapOf<Long, Set<Long>>()
    val queue = mutableStateListOf<Pending>()
    val saved = mutableStateListOf<Long>()
    private val clear = HashMap<Long, Pair<Long, Msg>>() // id -> (rev, version déchiffrée)

    fun user(id: Long) = users[id] ?: User(id, "Quelqu’un", 7)
    fun other(c: Conv) = user(c.members.firstOrNull { it.id != me }?.id ?: 0)
    fun title(c: Conv) = if (c.group) c.title else other(c).name
    fun thread(conv: Long) = msgs.values.filter { it.conv == conv }.sortedBy { it.id }
    fun last(c: Conv) = msgs.values.filter { it.conv == c.id }.maxOfOrNull { it.id } ?: c.id
    fun recent() = convs.values.sortedWith(compareByDescending<Conv> { it.pinned }.thenByDescending { last(it) })

    fun start() {
        val origin = keep.origin ?: return; val pin = keep.pin ?: return
        link?.close()
        link = Link(origin, pin, { keep.token }) { on(it) }.also { it.open() }
    }
    fun stop() { link?.close(); link = null }

    private fun on(e: JSONObject) {
        when (e.optString("t")) {
            "hello" -> { me = e.getLong("me"); device = e.optString("device"); owner = e.optBoolean("owner"); online = true; absorb(e.getJSONObject("d"))
                calls.clear(); e.optJSONArray("calls")?.let { a -> for (i in 0 until a.length()) call(a.getJSONObject(i)) }; flush() }
            "call" -> call(e)
            "statuses" -> { statuses.clear(); told(e.optJSONArray("list")) }
            "net" -> note = if (e.optString("lan").isEmpty()) "L’ordinateur qui héberge a perdu son réseau. Tes messages partiront à son retour."
                else if (e.optBoolean("moved")) "L’ordinateur a changé de réseau : son adresse a changé. Demande une nouvelle invitation si la connexion ne revient pas."
                else "Réseau retrouvé."
            "sync" -> absorb(e.getJSONObject("d"))
            "down" -> { online = false; present.clear() }
            "online" -> { present.clear(); present.addAll(e.optJSONArray("ids").longs()) }
            "typing" -> { val c = e.getLong("conv"); val u = e.getLong("user"); typing[c] = (typing[c] ?: emptySet()) + u
                main.postDelayed({ typing[c]?.let { typing[c] = it - u } }, 5000) } // comme la page web : 5 s sans nouvelle, on efface.
            "bye" -> { stop(); keep.token = null; signedOut = if (e.optString("why") == "removed") "Ton compte a été retiré de ce groupe." else "Ta session a expiré sur cet appareil. Demande une nouvelle invitation." }
        }
    }

    private fun absorb(d: JSONObject) {
        if (d.optBoolean("fresh")) { msgs.clear(); statuses.clear() }
        hidden = d.optBoolean("hidden")
        d.optJSONArray("blocked")?.let { blocked.clear(); blocked.addAll(it.longs()) }
        told(d.optJSONArray("status"))
        d.optJSONArray("users")?.let { a -> for (i in 0 until a.length()) parseUser(a.getJSONObject(i)).let { users[it.id] = it } }
        d.optJSONArray("convs")?.let { a -> for (i in 0 until a.length()) parseConv(a.getJSONObject(i)).let { convs[it.id] = it } }
        val ids = d.optJSONArray("ids").longs().toSet()
        convs.keys.filter { it !in ids }.forEach { gone -> convs.remove(gone); msgs.values.filter { it.conv == gone }.forEach { msgs.remove(it.id) } }
        d.optJSONArray("msgs")?.let { a -> for (i in 0 until a.length()) {
            val m = parseMsg(a.getJSONObject(i)); msgs[m.id] = m
            typing[m.conv]?.let { typing[m.conv] = it - m.from }
            if (m.from == me) a.getJSONObject(i).optString("cid").takeIf { it.isNotEmpty() }?.let { cid -> queue.removeAll { it.cid == cid } }
        } }
        d.optJSONArray("saved")?.let { saved.clear(); saved.addAll(it.longs()) }
    }

    /** Version lisible d'un message ; dans une conversation secrète, déchiffrée sur l'appareil. */
    fun view(m: Msg): Msg {
        val c = convs[m.conv]
        if (c == null || !c.secret || m.del || !m.text.startsWith("e1.")) return m
        clear[m.id]?.let { (rev, v) -> if (rev == m.rev) return v }
        val v = runCatching {
            val e = secret.open(c, me, m.text)
            val kind = if (e.optString("k") == "code") "code" else if (m.kind == "file") "file" else "text"
            m.copy(kind = kind, text = e.optString("t"), meta = JSONObject().put("lang", e.optString("l")).put("voice", e.optInt("v")).put("ms", e.optLong("ms")),
                file = m.file?.copy(name = e.optString("n", "fichier"), mime = e.optString("m"), size = e.optLong("s", m.file.size), nonce = e.optString("x")))
        }.getOrElse { m.copy(kind = "text", text = "🔒 Illisible sur cet appareil : la clé de cette conversation n’y est pas.", locked = true) }
        clear[m.id] = m.rev to v
        return v
    }
    fun preview(m: Msg): String {
        val v = view(m)
        if (v.del) return "Message supprimé"
        return when (v.kind) {
            "file" -> if (v.meta.optInt("voice") == 1) "Message vocal" else if (v.file?.mime?.startsWith("image/") == true) "Photo" else v.file?.name ?: "Fichier"
            "code" -> "Extrait de code"; "poll" -> "Sondage : " + v.text; "share" -> "Application partagée : " + v.text; "call" -> "Appel"
            else -> v.text.replace(Regex("""\*\*|__|~~|`|\|\|"""), "")
        }
    }

    /** État d'une conversation secrète vu de cet appareil. */
    fun secretState(c: Conv): String {
        val mine = c.members.firstOrNull { it.id == me }; val o = c.members.firstOrNull { it.id != me }
        return when { mine?.key == null -> "invite"; mine.dev != device -> "elsewhere"; o?.key == null -> "wait"; else -> "ok" }
    }

    fun ask(op: String, body: JSONObject = JSONObject(), done: (JSONObject) -> Unit = {}) = link?.ask(op, body, done) ?: done(JSONObject().put("err", "Pas de connexion."))

    // Envois : en file d'attente, partent au retour du réseau, dans l'ordre, une seule fois.
    private fun call(e: JSONObject) {
        val conv = e.getLong("conv"); val ps = e.optJSONArray("peers") ?: JSONArray()
        val who = List(ps.length()) { ps.getJSONObject(it).optLong("user") }
        if (who.isEmpty()) calls.remove(conv) else calls[conv] = Call(conv, who)
    }
    private fun told(a: JSONArray?) {
        if (a == null) return
        val now = System.currentTimeMillis()
        for (i in 0 until a.length()) {
            val s = a.getJSONObject(i); val id = s.getLong("id")
            if (s.optBoolean("del")) { statuses.remove(id); continue }
            val f = s.optJSONObject("file")
            val views = s.optJSONArray("views")?.let { v -> List(v.length()) { v.getJSONObject(it).let { x -> x.getLong("user") to x.optLong("at") } } }
            statuses[id] = Status(id, s.getLong("user"), s.optInt("color"), s.optLong("at"), now + s.optLong("left"), s.optString("text"),
                f?.let { FileRef(it.getLong("id"), "statut", it.optString("mime"), it.optLong("size")) }, s.optBoolean("seen"), s.optInt("except"), views)
        }
    }
    fun statusOf(user: Long) = statuses.values.filter { it.user == user && it.until > System.currentTimeMillis() }.sortedBy { it.id }
    /** Ordre des statuts des autres : ceux pas encore vus d'abord, puis les plus récents. */
    fun stories(): List<Long> = statuses.values.map { it.user }.distinct().filter { it != me && !user(it).gone && statusOf(it).isNotEmpty() }
        .sortedWith(compareByDescending<Long> { u -> statusOf(u).any { !it.seen } }.thenByDescending { u -> statusOf(u).last().id })
    fun seeStatus(s: Status) { if (s.user == me || s.seen) return; statuses[s.id] = s.copy(seen = true); ask("status.view", JSONObject().put("status", s.id)) }
    fun replyStatus(s: Status, text: String) = ask("direct", JSONObject().put("user", s.user)) { r ->
        if (r.has("conv")) { queue.add(Pending(uid(), r.getLong("conv"), "text", text, 0, JSONObject().put("status", s.text.take(60).ifEmpty { "Photo" }))); flush(); note = "Réponse envoyée à ${user(s.user).name}" }
    }
    /** Publie un statut ; même identifiant à chaque essai, une coupure ne publie jamais deux fois. Fil secondaire pour la photo. */
    fun postStatus(cid: String, text: String, color: Int, photo: Pair<String, ByteArray>?, except: List<Long>, done: (String?) -> Unit) = io.execute {
        try {
            var file = 0L
            if (photo != null) {
                val d = await("file", JSONObject().put("conv", 0).put("name", "statut").put("mime", photo.first).put("size", photo.second.size))
                if (d.has("err")) throw IllegalStateException(d.getString("err"))
                file = d.getLong("file"); link!!.upload(file, photo.second) {}
            }
            val r = await("status.post", JSONObject().put("cid", cid).put("text", text).put("color", color).put("file", file).put("except", JSONArray(except)))
            main.post { done(if (r.optBoolean("cut")) "Pas de connexion. Réessaie au retour du réseau." else r.optString("err").ifEmpty { null }) }
        } catch (e: Exception) { main.post { done(e.message ?: "Publication impossible.") } }
    }
    /** Réponse d'une action, attendue depuis un fil secondaire. */
    private fun await(op: String, body: JSONObject): JSONObject {
        val lock = Object(); var got: JSONObject? = null
        main.post { ask(op, body) { synchronized(lock) { got = it; lock.notify() } } }
        synchronized(lock) { val end = System.currentTimeMillis() + 30000; while (got == null && System.currentTimeMillis() < end) lock.wait(1000) }
        return got ?: JSONObject().put("err", "Pas de réponse.").put("cut", true)
    }
    fun allMsgs(kind: String) = msgs.values.filter { it.kind == kind }.sortedByDescending { it.id }

    fun send(conv: Long, text: String, reply: Long = 0) {
        val c = convs[conv] ?: return
        val fence = Regex("""^```(\w*)\n?([\s\S]*?)\n?```$""").find(text.trim())
        val kind = if (fence != null) "code" else "text"; val body = fence?.groupValues?.get(2) ?: text.trim()
        val meta = fence?.groupValues?.get(1)?.takeIf { it.isNotEmpty() }?.let { JSONObject().put("lang", it) }
        val p = if (c.secret) Pending(uid(), conv, "text", secret.seal(c, me, JSONObject().put("k", kind).put("t", body).put("l", meta?.optString("lang") ?: "")), reply, null, sealed = true)
                else Pending(uid(), conv, kind, body, reply, meta)
        queue.add(p); flush()
    }
    fun poll(conv: Long, question: String, options: List<String>, multi: Boolean) {
        queue.add(Pending(uid(), conv, "poll", question, 0, JSONObject().put("opts", JSONArray(options)).put("multi", multi))); flush()
    }
    private val flying = HashSet<String>()
    fun flush() {
        for (q in queue.toList()) {
            if (flying.size >= 16) break
            if (q.err != null || q.cid in flying) continue
            flying += q.cid
            val body = JSONObject().put("conv", q.conv).put("cid", q.cid).put("kind", q.kind).put("text", q.text)
            if (q.reply != 0L) body.put("reply", q.reply); q.meta?.let { body.put("meta", it) }
            ask("post", body) { r ->
                flying -= q.cid
                if (r.optBoolean("cut")) return@ask
                if (r.has("err")) { val i = queue.indexOf(q); if (i >= 0) queue[i] = q.copy(err = r.getString("err")) } else queue.remove(q)
                flush()
            }
        }
    }

    fun markRead(conv: Long) { val c = convs[conv] ?: return; if (c.unread == 0) return; thread(conv).lastOrNull()?.let { ask("read", JSONObject().put("conv", conv).put("upto", it.id)) } }
    fun react(m: Msg, emoji: String) = ask("react", JSONObject().put("msg", m.id).put("emoji", emoji).put("on", m.react[emoji]?.contains(me) != true))
    fun vote(m: Msg, i: Int) {
        val mine = m.votes.filterValues { me in it }.keys
        val picked = if (m.meta.optBoolean("multi")) (if (i in mine) mine - i else mine + i) else if (i in mine) emptySet() else setOf(i)
        ask("vote", JSONObject().put("msg", m.id).put("opts", JSONArray(picked.toList())))
    }
    fun openSecret(user: Long, done: (Long?) -> Unit) {
        val pub = runCatching { secret.newKey() }.getOrElse { done(null); return }
        ask("secret", JSONObject().put("user", user).put("key", pub)) { done(if (it.has("conv")) it.getLong("conv") else null) }
    }
    fun acceptSecret(c: Conv) { val pub = runCatching { secret.newKey() }.getOrNull() ?: return; ask("secret.accept", JSONObject().put("conv", c.id).put("key", pub)) }

    /** Fichier : chiffré d'abord dans une conversation secrète. Fil secondaire, puis publication. */
    fun attach(conv: Long, name: String, mime: String, data: ByteArray, done: (String?) -> Unit) {
        val c = convs[conv] ?: return
        io.execute {
            try {
                var bytes = data; var text = ""; var fname = name; var fmime = mime
                if (c.secret) {
                    if (data.size > 200_000_000) throw IllegalStateException("Une conversation secrète accepte 200 Mo par fichier.")
                    val (sealed, nonce) = secret.sealFile(c, me, data)
                    text = secret.seal(c, me, JSONObject().put("k", "file").put("t", "").put("n", name).put("m", mime).put("s", data.size).put("x", nonce))
                    bytes = sealed; fname = "secret"; fmime = "application/octet-stream"
                }
                val d = await("file", JSONObject().put("conv", conv).put("name", fname).put("mime", fmime).put("size", bytes.size))
                if (d.has("err")) throw IllegalStateException(d.getString("err"))
                link!!.upload(d.getLong("file"), bytes) {}
                main.post {
                    ask("post", JSONObject().put("conv", conv).put("cid", uid()).put("kind", "file").put("file", d.getLong("file")).put("text", text)) { done(it.optString("err").ifEmpty { null }) }
                }
            } catch (e: Exception) { main.post { done(e.message ?: "Envoi impossible.") } }
        }
    }
    /** Contenu lisible d'un fichier (déchiffré si secret). Fil secondaire. */
    fun fetch(m: Msg): ByteArray {
        val raw = link!!.download(m.file!!.id)
        val c = convs[m.conv]
        return if (c?.secret == true && m.file.nonce != null) secret.openFile(c, me, raw, m.file.nonce) else raw
    }
    fun background(task: () -> Unit) = io.execute(task)

    fun logout() { val t = keep.token; if (t != null) ask("logout", JSONObject().put("token", t)); stop(); keep.forget(); signedOut = "Tu es déconnecté." }
}
