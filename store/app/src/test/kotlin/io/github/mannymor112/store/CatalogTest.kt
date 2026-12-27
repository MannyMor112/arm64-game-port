package io.github.mannymor112.store

import io.github.mannymor112.store.core.*
import kotlinx.serialization.json.Json
import org.junit.Assert.*
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.File
import java.security.KeyPairGenerator
import java.security.Signature
import java.security.spec.ECGenParameterSpec
import java.util.Base64

class CatalogTest {
    private fun pair() = KeyPairGenerator.getInstance("EC").apply { initialize(ECGenParameterSpec("secp256r1")) }.generateKeyPair()
    private val primary = pair()
    private val backup = pair()
    private val b64 = Base64.getEncoder()
    private val reader = CatalogReader(mapOf("primary" to b64.encodeToString(primary.public.encoded), "backup" to b64.encodeToString(backup.public.encoded)))

    private fun envelope(payload: String, key: String = "primary", with: java.security.KeyPair = primary, context: ByteArray = CatalogReader.CONTEXT): ByteArray {
        val sig = Signature.getInstance("SHA256withECDSA").run { initSign(with.private); update(context); update(payload.toByteArray()); sign() }
        return Json.encodeToString(Envelope(b64.encodeToString(payload.toByteArray()), listOf(Envelope.Sig(key, b64.encodeToString(sig))))).toByteArray()
    }

    private fun json(sequence: Long = 5, schema: Int = 1, games: List<App> = listOf(game()), extra: String = "") =
        """{"schema":$schema,"sequence":$sequence,$extra"games":${Json.encodeToString(games)}}"""

    private fun refused(reason: CatalogException.Reason, block: () -> Unit) = assertEquals(reason, assertThrows(CatalogException::class.java, block).reason)

    @Test fun readsASignedCatalog() = assertEquals("Game", reader.read(envelope(json())).games.single().name)

    @Test fun acceptsTheBackupKey() = assertEquals(1, reader.read(envelope(json(), "backup", backup)).games.size)

    @Test fun refusesForeignKeysAndChangedContent() {
        refused(CatalogException.Reason.BAD_SIGNATURE) { reader.read(envelope(json(), "primary", pair())) }
        refused(CatalogException.Reason.BAD_SIGNATURE) { reader.read(envelope(json(), "unknown")) }
        refused(CatalogException.Reason.BAD_SIGNATURE) { reader.read(envelope(json(), "primary", backup)) }
        val good = Json.decodeFromString<Envelope>(envelope(json()).decodeToString())
        val evil = good.copy(payload = b64.encodeToString(json(games = listOf(game(name = "Evil"))).toByteArray()))
        refused(CatalogException.Reason.BAD_SIGNATURE) { reader.read(Json.encodeToString(evil).toByteArray()) }
        refused(CatalogException.Reason.BAD_SIGNATURE) { reader.read(Json.encodeToString(good.copy(signatures = emptyList())).toByteArray()) }
    }

    @Test fun aSignatureForAnotherPurposeDoesNotCount() =
        refused(CatalogException.Reason.BAD_SIGNATURE) { reader.read(envelope(json(), context = ByteArray(0))) }

    @Test fun refusesAnOlderCatalogButNotTheSameOne() {
        refused(CatalogException.Reason.ROLLBACK) { reader.read(envelope(json(sequence = 4)), newestSeen = 5) }
        assertEquals(5, reader.read(envelope(json()), newestSeen = 5).sequence)
    }

    @Test fun aNewerLayoutAsksForANewStoreEvenIfItsShapeIsUnknown() =
        refused(CatalogException.Reason.TOO_NEW) { reader.read(envelope("""{"schema":2,"sequence":9,"games":{"totally":"different"}}""")) }

    @Test fun garbageIsMalformed() {
        for (text in listOf("", "<html>Log in to the Wi-Fi</html>", "{}", """{"payload":"%%%","signatures":[]}"""))
            refused(CatalogException.Reason.MALFORMED) { reader.read(text.toByteArray()) }
    }

    @Test fun ignoresFieldsOfTheFuture() = assertEquals(1, reader.read(envelope(json(extra = "\"later\":[1],"))).games.size)

    @Test fun oneBadEntryDoesNotHideTheOthers() {
        val bad = listOf(
            game(pkg = "bad package"), game(pkg = "a.b", signers = emptyList()), game(pkg = "a.c", sha = "short"),
            game(pkg = "a.d", url = "http://plain/x.apk"), game(pkg = "a.e").let { it.copy(release = it.release.copy(files = emptyList())) },
            game(pkg = "a.f").copy(icon = Asset("https://x/i", "0".repeat(64), 1L shl 40)),
        )
        assertEquals(listOf("org.example.game"), reader.read(envelope(json(games = bad + game() + game()))).games.map { it.packageName })
    }

    /** The catalog that store.py really wrote, read with the keys that are really in the app. */
    @Test fun readsTheRealCatalog() {
        val path = System.getProperty("store.catalog")
        assumeTrue("no -PstoreCatalog", path != null)
        val catalog = CatalogReader().read(File(path!!).readBytes())
        assertTrue(catalog.games.isNotEmpty())
        assertEquals(catalog.games.size, Json.parseToJsonElement(Base64.getDecoder().decode(Json.decodeFromString<Envelope>(File(path).readText()).payload).decodeToString()).let { (it as kotlinx.serialization.json.JsonObject)["games"] as kotlinx.serialization.json.JsonArray }.size)
    }
}
