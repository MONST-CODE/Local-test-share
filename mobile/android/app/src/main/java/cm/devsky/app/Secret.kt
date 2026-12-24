// DEVSKY — Secret.kt — conversations secrètes, compatibles avec web/secret.js :
// un téléphone Android et un navigateur se lisent, octet pour octet.
//
//   ECDH P-256 -> HKDF-SHA-256 (sel « devsky secret <id> », info = clés publiques
//   triées jointes par « | ») -> AES-256-GCM, données associées « devsky/<id>/m ».
//   Texte : « e1. » + base64(iv 12 octets | chiffré | étiquette 16 octets).
//   Fichiers : morceaux de 64 Kio, nonce de départ dont les octets 8 à 11 sont
//   combinés (XOR) au numéro du morceau, données associées « …/f<i>/<total> ».
// La clé privée reste sur le téléphone, chiffrée par une clé du Keystore Android.
// Aucun algorithme écrit ici : HKDF est la construction de la RFC 5869 sur HMAC.
package cm.devsky.app

import android.content.Context
import org.json.JSONObject
import java.security.KeyFactory
import java.security.KeyPairGenerator
import java.security.MessageDigest
import java.security.spec.ECGenParameterSpec
import java.security.spec.PKCS8EncodedKeySpec
import java.security.spec.X509EncodedKeySpec
import javax.crypto.Cipher
import javax.crypto.KeyAgreement
import javax.crypto.Mac
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.SecretKeySpec
import java.security.SecureRandom

/** Le cœur, sans rien d'Android : testé sur la JVM contre des vecteurs de web/secret.js. */
object Seal {
    const val PART = 65536
    // En-tête SubjectPublicKeyInfo d'une clé P-256 non compressée : ce qui précède les 65 octets bruts.
    private val SPKI = "3059301306072a8648ce3d020106082a8648ce3d030107034200".chunked(2).map { it.toInt(16).toByte() }.toByteArray()
    val EMO = listOf("🐶", "🐱", "🦁", "🐯", "🦊", "🐻", "🐼", "🐨", "🐸", "🐵", "🦉", "🐧", "🐢", "🐙", "🦋", "🐝", "🌵", "🌻", "🍀", "🍁", "🍄", "🌍", "🌙", "⭐", "🔥", "🌈", "⚡", "💧", "🍎", "🍋", "🍇", "🍉", "🥥", "🥑", "🌽", "🍞", "🧀", "🍕", "⚽", "🏀", "🎲", "🎸", "🎺", "🚗", "🚲", "🚀", "⛵", "🏠", "⏰", "💡", "🔑", "📌", "🎁", "🎈", "📷", "🔔", "💎", "👑", "🧭", "🧩", "🎯", "🐳", "🦒", "🍒")
    fun enc(b: ByteArray): String = java.util.Base64.getEncoder().encodeToString(b)
    fun dec(s: String): ByteArray = java.util.Base64.getDecoder().decode(s)

    /** Nouvelle paire : (clé publique brute en base64, clé privée PKCS#8). */
    fun pair(): Pair<String, ByteArray> {
        val p = KeyPairGenerator.getInstance("EC").apply { initialize(ECGenParameterSpec("secp256r1")) }.generateKeyPair()
        return enc(p.public.encoded.takeLast(65).toByteArray()) to p.private.encoded
    }
    private fun hkdf(ikm: ByteArray, salt: ByteArray, info: ByteArray): ByteArray {
        val mac = Mac.getInstance("HmacSHA256")
        mac.init(SecretKeySpec(salt, "HmacSHA256")); val prk = mac.doFinal(ikm)
        mac.init(SecretKeySpec(prk, "HmacSHA256")); mac.update(info); mac.update(1)
        return mac.doFinal() // 32 octets : un seul bloc suffit (RFC 5869).
    }
    /** Clé commune : ECDH, puis HKDF-SHA-256 comme web/secret.js. */
    fun shared(conv: Long, ownPkcs8: ByteArray, ownPub: String, otherPub: String): ByteArray {
        val own = KeyFactory.getInstance("EC").generatePrivate(PKCS8EncodedKeySpec(ownPkcs8))
        val other = KeyFactory.getInstance("EC").generatePublic(X509EncodedKeySpec(SPKI + dec(otherPub)))
        val bits = KeyAgreement.getInstance("ECDH").apply { init(own); doPhase(other, true) }.generateSecret()
        return hkdf(bits, "devsky secret $conv".toByteArray(), listOf(ownPub, otherPub).sorted().joinToString("|").toByteArray())
    }
    private fun aad(conv: Long, x: String) = "devsky/$conv/$x".toByteArray()
    private fun gcm(mode: Int, key: ByteArray, iv: ByteArray, aad: ByteArray) =
        Cipher.getInstance("AES/GCM/NoPadding").apply { init(mode, SecretKeySpec(key, "AES"), GCMParameterSpec(128, iv)); updateAAD(aad) }

    fun seal(conv: Long, key: ByteArray, json: String): String {
        val iv = ByteArray(12).also { SecureRandom().nextBytes(it) }
        return "e1." + enc(iv + gcm(Cipher.ENCRYPT_MODE, key, iv, aad(conv, "m")).doFinal(json.toByteArray()))
    }
    fun open(conv: Long, key: ByteArray, text: String): String {
        require(text.startsWith("e1.")) { "pas chiffré" }
        val raw = dec(text.substring(3))
        return String(gcm(Cipher.DECRYPT_MODE, key, raw.copyOfRange(0, 12), aad(conv, "m")).doFinal(raw, 12, raw.size - 12))
    }
    private fun nonce(start: ByteArray, i: Int) = start.copyOf().also { n ->
        for (k in 0..3) n[8 + k] = (n[8 + k].toInt() xor (i ushr (24 - 8 * k))).toByte()
    }
    fun sealFile(conv: Long, key: ByteArray, data: ByteArray): Pair<ByteArray, String> {
        val start = ByteArray(12).also { SecureRandom().nextBytes(it) }
        val total = maxOf(1, (data.size + PART - 1) / PART)
        val out = java.io.ByteArrayOutputStream(data.size + 16 * total)
        for (i in 0 until total) out.write(gcm(Cipher.ENCRYPT_MODE, key, nonce(start, i), aad(conv, "f$i/$total")).doFinal(data, i * PART, minOf(PART, data.size - i * PART)))
        return out.toByteArray() to enc(start)
    }
    fun openFile(conv: Long, key: ByteArray, data: ByteArray, start: String): ByteArray {
        val s = dec(start); val step = PART + 16
        val total = maxOf(1, (data.size + step - 1) / step)
        val out = java.io.ByteArrayOutputStream(data.size)
        for (i in 0 until total) out.write(gcm(Cipher.DECRYPT_MODE, key, nonce(s, i), aad(conv, "f$i/$total")).doFinal(data, i * step, minOf(step, data.size - i * step)))
        return out.toByteArray()
    }
    /** Même empreinte sur les deux appareils = aucune clé substituée en chemin. */
    fun print(keys: List<String>): Pair<String, String> {
        val h = MessageDigest.getInstance("SHA-256").digest(keys.sorted().joinToString("|").toByteArray())
        return h.take(8).joinToString(" ") { EMO[(it.toInt() and 255) % 64] } to h.copyOfRange(8, 24).joinToString("") { "%02x".format(it) }.chunked(4).joinToString(" ")
    }
}

/** Les clés privées sur le téléphone, chiffrées par une clé du Keystore Android. */
class Secret(context: Context) {
    private val keep = Keep(context)
    private val cache = HashMap<String, ByteArray>()

    /** Nouvelle paire pour une conversation : la clé publique part au nœud, la privée reste ici. */
    fun newKey(): String { val (pub, priv) = Seal.pair(); keep.raw("sk:$pub", keep.seal(priv)); return pub }

    private fun key(c: Conv, me: Long): ByteArray {
        val a = c.members.first { it.id == me }; val b = c.members.first { it.id != me }
        val id = "${c.id}${a.key}${b.key}"
        cache[id]?.let { return it }
        val sealed = keep.raw("sk:${a.key}") ?: throw IllegalStateException("clé absente de cet appareil")
        return Seal.shared(c.id, keep.open(sealed), a.key!!, b.key!!).also { cache[id] = it }
    }
    fun seal(c: Conv, me: Long, obj: JSONObject) = Seal.seal(c.id, key(c, me), obj.toString())
    fun open(c: Conv, me: Long, text: String) = JSONObject(Seal.open(c.id, key(c, me), text))
    fun sealFile(c: Conv, me: Long, data: ByteArray) = Seal.sealFile(c.id, key(c, me), data)
    fun openFile(c: Conv, me: Long, data: ByteArray, start: String) = Seal.openFile(c.id, key(c, me), data, start)
    fun print(c: Conv) = Seal.print(c.members.mapNotNull { it.key })
}
