// DEVSKY — InteropTest.kt — l'application Android lit ce que la page web chiffre.
// vectors.json vient du vrai web/secret.js (mobile/tools/vectors.mjs) : clé A du
// « navigateur », clé B du « téléphone », un message et un fichier de deux morceaux.
package cm.devsky.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import java.security.MessageDigest

class InteropTest {
    private val v = javaClass.getResource("/vectors.json")!!.readText()
    private fun s(name: String) = Regex("\"$name\": ?\"([^\"]*)\"").find(v)!!.groupValues[1]
    private val conv = Regex("\"conv\": ?(\\d+)").find(v)!!.groupValues[1].toLong()
    private val key by lazy { Seal.shared(conv, Seal.dec(s("privB")), s("pubB"), s("pubA")) }

    @Test fun lit_un_message_de_la_page_web() {
        val plain = Seal.open(conv, key, s("text"))
        assertTrue(plain, plain.contains("Bonjour 👋 depuis la page web — **gras**"))
        assertTrue(plain.contains("\"k\":\"text\""))
    }

    @Test fun lit_un_fichier_de_la_page_web() {
        val out = Seal.openFile(conv, key, Seal.dec(s("file")), s("nonce"))
        assertEquals(70000, out.size)
        assertEquals(s("plainSha256"), MessageDigest.getInstance("SHA-256").digest(out).joinToString("") { "%02x".format(it) })
    }

    @Test fun meme_empreinte_que_la_page_web() {
        val (emoji, code) = Seal.print(listOf(s("pubA"), s("pubB")))
        assertEquals(s("emoji"), emoji)
        assertEquals(s("code"), code)
    }

    @Test fun refuse_un_message_falsifie_ou_deplace() {
        val raw = Seal.dec(s("text").substring(3)).also { it[20] = (it[20].toInt() xor 1).toByte() }
        try { Seal.open(conv, key, "e1." + Seal.enc(raw)); fail("falsifié mais accepté") } catch (_: javax.crypto.AEADBadTagException) {}
        try { Seal.open(conv + 1, key, s("text")); fail("autre conversation mais accepté") } catch (_: javax.crypto.AEADBadTagException) {}
    }

    @Test fun refuse_un_fichier_tronque() {
        val f = Seal.dec(s("file"))
        try { Seal.openFile(conv, key, f.copyOf(65536 + 16), s("nonce")); fail("tronqué mais accepté") } catch (_: javax.crypto.AEADBadTagException) {}
    }

    @Test fun aller_retour_android() {
        val (sealed, nonce) = Seal.sealFile(conv, key, ByteArray(0))
        assertEquals(16, sealed.size)
        assertEquals(0, Seal.openFile(conv, key, sealed, nonce).size)
        assertEquals("{\"t\":\"é\"}", Seal.open(conv, key, Seal.seal(conv, key, "{\"t\":\"é\"}")))
    }
}
