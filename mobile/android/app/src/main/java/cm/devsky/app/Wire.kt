// DEVSKY — Wire.kt — liaison avec le nœud : TLS épinglé, entrée, WebSocket, fichiers.
//
// Le nœud crée son propre certificat. Au lieu de l'avertissement d'un navigateur,
// l'application montre son empreinte SHA-256 avant le moindre octet utile : la
// personne la compare à celle affichée sous le code QR, puis l'application ne fait
// plus confiance qu'à ce certificat-là (épinglage exact du certificat).
package cm.devsky.app

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import org.json.JSONObject
import java.security.KeyStore
import java.security.MessageDigest
import java.security.cert.CertificateException
import java.security.cert.X509Certificate
import java.util.concurrent.TimeUnit
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import javax.net.ssl.SSLContext
import javax.net.ssl.X509TrustManager

fun sha256(b: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(b)
fun ByteArray.hex() = joinToString("") { "%02x".format(it) }
fun b64(b: ByteArray): String = Base64.encodeToString(b, Base64.NO_WRAP)
fun unb64(s: String): ByteArray = Base64.decode(s, Base64.NO_WRAP)

/** N'accepte qu'un certificat, désigné par son empreinte. `expected` nul : relève l'empreinte et refuse. */
class Pin(private val expected: String?) : X509TrustManager {
    @Volatile var seen: String? = null
    override fun checkServerTrusted(chain: Array<out X509Certificate>, authType: String?) {
        val print = sha256(chain[0].encoded).hex()
        seen = print
        if (expected == null || !MessageDigest.isEqual(print.toByteArray(), expected.toByteArray())) throw CertificateException("certificat inattendu")
    }
    override fun checkClientTrusted(chain: Array<out X509Certificate>, authType: String?) = throw CertificateException()
    override fun getAcceptedIssuers(): Array<X509Certificate> = emptyArray()
}

fun client(pin: Pin): OkHttpClient {
    val tls = SSLContext.getInstance("TLS").apply { init(null, arrayOf(pin), null) }
    return OkHttpClient.Builder().sslSocketFactory(tls.socketFactory, pin)
        // Le nœud nomme l'appareil d'après ce nom : « Application sur Android ».
        .addInterceptor { it.proceed(it.request().newBuilder().header("User-Agent", "DEVSKY Android").build()) }
        .hostnameVerifier { _, _ -> true } // l'adresse IP change ; le certificat, lui, est épinglé à l'octet près.
        .connectTimeout(10, TimeUnit.SECONDS).readTimeout(60, TimeUnit.SECONDS).pingInterval(25, TimeUnit.SECONDS).build()
}

/** Lien d'invitation : https://192.168.1.20:23701/#i=K7QF-2MXA-9TRD-4BCS */
data class Invite(val origin: String, val code: String)
fun parseInvite(text: String): Invite? {
    val m = Regex("""(https://[0-9A-Za-z.\-\[\]:]+)/?#i=([0-9A-Za-z\-]{16,24})""").find(text.trim()) ?: return null
    return Invite(m.groupValues[1], m.groupValues[2])
}

/** Jeton de session chiffré par une clé du Keystore Android, jamais écrit en clair. */
class Keep(context: Context) {
    private val prefs = context.getSharedPreferences("devsky", Context.MODE_PRIVATE)
    private fun key(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getEntry("devsky-session", null) as? KeyStore.SecretKeyEntry)?.let { return it.secretKey }
        val g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        g.init(KeyGenParameterSpec.Builder("devsky-session", KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build())
        return g.generateKey()
    }
    fun seal(plain: ByteArray): String { val c = Cipher.getInstance("AES/GCM/NoPadding"); c.init(Cipher.ENCRYPT_MODE, key()); return b64(c.iv + c.doFinal(plain)) }
    fun open(sealed: String): ByteArray { val raw = unb64(sealed); val c = Cipher.getInstance("AES/GCM/NoPadding"); c.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, raw, 0, 12)); return c.doFinal(raw, 12, raw.size - 12) }

    var origin: String? get() = prefs.getString("origin", null); set(v) = prefs.edit().putString("origin", v).apply()
    var pin: String? get() = prefs.getString("pin", null); set(v) = prefs.edit().putString("pin", v).apply()
    var token: String?
        get() = prefs.getString("token", null)?.let { runCatching { String(open(it)) }.getOrNull() }
        set(v) = prefs.edit().putString("token", v?.let { seal(it.toByteArray()) }).apply()
    fun forget() = prefs.edit().clear().apply()
    fun raw(name: String) = prefs.getString(name, null)
    fun raw(name: String, value: String?) = prefs.edit().putString(name, value).apply()
}

private val JSON = "application/json".toMediaType()
private fun Response.json(): JSONObject = use { runCatching { JSONObject(it.body.string()) }.getOrElse { JSONObject().put("err", "Réponse illisible.") } }

/** Requête d'entrée, hors WebSocket. Lance sur un fil secondaire. */
fun postJson(http: OkHttpClient, origin: String, path: String, body: JSONObject): JSONObject = try {
    http.newCall(Request.Builder().url(origin + path).header("Origin", origin).post(body.toString().toRequestBody(JSON)).build()).execute().json()
} catch (e: Exception) { JSONObject().put("err", "Pas de connexion. Vérifie que tu es sur le même Wi-Fi.").put("cut", true) }

/** Relève l'empreinte du certificat sans rien envoyer d'autre que la poignée de main TLS. */
fun probe(origin: String): String? {
    val pin = Pin(null)
    runCatching { client(pin).newCall(Request.Builder().url("$origin/").head().build()).execute().close() }
    return pin.seen
}

/**
 * Liaison temps réel. Les réponses arrivent par `re`, les événements par [onEvent],
 * toujours sur le fil principal. Reconnexion automatique, attente croissante.
 */
class Link(private val origin: String, pin: String, private val token: () -> String?, private val onEvent: (JSONObject) -> Unit) {
    val http = client(Pin(pin))
    private val main = Handler(Looper.getMainLooper())
    private var ws: WebSocket? = null
    private var n = 1L
    private val wait = HashMap<Long, (JSONObject) -> Unit>()
    private var delay = 500L
    private var closed = false
    var rev = 0L
    var up = false; private set

    fun open() {
        if (ws != null || closed) return
        val t = token() ?: return
        val req = Request.Builder().url(origin.replace("https", "wss") + "/ws").header("Origin", origin).build()
        ws = http.newWebSocket(req, object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) { webSocket.send(JSONObject().put("token", t).put("since", rev).toString()) }
            override fun onMessage(webSocket: WebSocket, text: String) {
                val m = runCatching { JSONObject(text) }.getOrNull() ?: return
                main.post {
                    if (webSocket !== ws) return@post
                    if (m.has("re")) { wait.remove(m.getLong("re"))?.invoke(m); return@post }
                    m.optJSONObject("d")?.let { rev = it.optLong("rev") }
                    if (m.optString("t") == "hello") { up = true; delay = 500 }
                    onEvent(m)
                }
            }
            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) { webSocket.close(1000, null) }
            override fun onClosed(webSocket: WebSocket, code: Int, reason: String) = lost(webSocket)
            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) = lost(webSocket)
        })
    }
    private fun lost(socket: WebSocket) = main.post {
        if (socket !== ws) return@post
        ws = null; val was = up; up = false
        wait.values.toList().forEach { it(JSONObject().put("err", "Connexion coupée.").put("cut", true)) }; wait.clear()
        if (was) onEvent(JSONObject().put("t", "down"))
        if (closed) return@post
        // Tous les téléphones ne reviennent pas à la même seconde : une part de hasard.
        main.postDelayed({ open() }, (delay * (0.7 + Math.random() * 0.6)).toLong()); delay = minOf(delay * 17 / 10, 15000)
    }
    fun retry() { delay = 500; open() }
    fun close() { closed = true; ws?.close(1000, null); ws = null; up = false }

    fun ask(op: String, body: JSONObject = JSONObject(), done: (JSONObject) -> Unit = {}) {
        val socket = ws
        if (!up || socket == null) { done(JSONObject().put("err", "Pas de connexion.").put("cut", true)); return }
        val id = n++
        wait[id] = done
        socket.send(body.put("id", id).put("op", op).toString())
        main.postDelayed({ wait.remove(id)?.let { it(JSONObject().put("err", "Pas de réponse.").put("cut", true)); ws?.cancel() } }, 20000)
    }

    /** Fichier : déclaré, puis envoyé par morceaux repris là où ils s'arrêtent. Fil secondaire. */
    fun upload(id: Long, data: ByteArray, progress: (Float) -> Unit) {
        var at = 0; var fails = 0
        while (at < data.size) {
            val part = minOf(data.size - at, 512 * 1024)
            try {
                val r = http.newCall(Request.Builder().url("$origin/api/file/$id?at=$at").header("Authorization", "Bearer ${token()}").header("Origin", origin)
                    .put(data.copyOfRange(at, at + part).toRequestBody(null)).build()).execute()
                val code = r.code; val j = r.json()
                if (code == 409 && j.has("have")) { at = j.getInt("have"); if (j.optBoolean("done")) break; continue }
                if (code != 200) throw IllegalStateException(j.optString("err", "Envoi refusé."))
                at = j.getInt("have"); fails = 0; progress(at.toFloat() / data.size)
            } catch (e: IllegalStateException) { throw e } catch (e: Exception) {
                if (++fails > 30) throw IllegalStateException("Le réseau ne tient pas. Réessaie plus tard.")
                Thread.sleep(minOf(500L * fails, 5000L))
            }
        }
    }
    /** Fil secondaire. */
    fun download(id: Long): ByteArray = http.newCall(Request.Builder().url("$origin/api/file/$id").header("Authorization", "Bearer ${token()}").build()).execute().use {
        if (!it.isSuccessful) throw IllegalStateException("indisponible"); it.body.bytes()
    }
}
