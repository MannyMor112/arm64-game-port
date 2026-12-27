package io.github.mannymor112.store.core

import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json
import java.security.KeyFactory
import java.security.Signature
import java.security.spec.X509EncodedKeySpec
import java.util.Base64

/** Newest catalog layout this app understands. */
const val SCHEMA = 1

@Serializable
data class Envelope(val payload: String, val signatures: List<Sig>) {
    @Serializable
    data class Sig(val key: String, val sig: String)
}

@Serializable
data class Catalog(
    val schema: Int,
    /** Goes up by one with every publication, so an old catalog cannot be replayed. */
    val sequence: Long,
    val generated: String = "",
    val store: App? = null,
    val games: List<App> = emptyList(),
)

@Serializable
data class App(
    val id: String,
    val packageName: String,
    val name: String,
    val summary: String = "",
    val description: String = "",
    val developer: String = "",
    /** Who made the Android build, when that is not the developer. */
    val porter: String = "",
    val category: String = "",
    val icon: Asset? = null,
    val banner: Asset? = null,
    val screenshots: List<Asset> = emptyList(),
    val licences: List<Licence> = emptyList(),
    val sourceUrl: String = "",
    val licencesUrl: String = "",
    val privacyUrl: String = "",
    val credits: String = "",
    /** Shown on the game's page, e.g. a known problem. */
    val notice: String = "",
    /** SHA-256 of the signing certificates the APK may carry. */
    val signers: List<String>,
    val release: Release,
    /** Lowest version code of this store that can handle the entry. */
    val minStoreVersion: Int = 1,
)

@Serializable
data class Licence(val what: String, val id: String, val url: String = "")

@Serializable
data class Asset(val url: String, val sha256: String, val size: Long, val description: String = "")

@Serializable
data class Release(
    val versionCode: Long,
    val versionName: String,
    val date: String = "",
    val minSdk: Int = 29,
    val abis: List<String> = listOf("arm64-v8a"),
    /** The APK, in order. More than one entry when it is split to fit a host's file size limit. */
    val files: List<Part>,
    val sha256: String,
    val changelog: String = "",
    /** What the game unpacks or downloads by itself after the first start. */
    val extraBytes: Long = 0,
) {
    val size: Long get() = files.sumOf { it.size }
}

@Serializable
data class Part(val url: String, val size: Long)

class CatalogException(val reason: Reason, message: String) : Exception(message) {
    enum class Reason { MALFORMED, BAD_SIGNATURE, TOO_NEW, ROLLBACK }
}

/** Turns downloaded bytes into a catalog, or refuses. Nothing in the payload is looked at before its signature is checked. */
class CatalogReader(private val keys: Map<String, String> = Config.CATALOG_KEYS) {

    fun read(bytes: ByteArray, newestSeen: Long = 0): Catalog {
        val envelope = parse { json.decodeFromString<Envelope>(bytes.decodeToString()) }
        val payload = parse { Base64.getDecoder().decode(envelope.payload) }
        if (envelope.signatures.none { verify(payload, it) }) {
            throw CatalogException(CatalogException.Reason.BAD_SIGNATURE, "no valid signature")
        }
        val head = parse { json.decodeFromString<Head>(payload.decodeToString()) }
        if (head.schema > SCHEMA) throw CatalogException(CatalogException.Reason.TOO_NEW, "schema ${head.schema}")
        if (head.sequence < newestSeen) {
            throw CatalogException(CatalogException.Reason.ROLLBACK, "sequence ${head.sequence} < $newestSeen")
        }
        val catalog = parse { json.decodeFromString<Catalog>(payload.decodeToString()) }
        // One bad entry must not take the other games away.
        val good = catalog.games.filter(::valid).distinctBy { it.packageName }
        return catalog.copy(store = catalog.store?.takeIf(::valid), games = good)
    }

    private fun verify(payload: ByteArray, sig: Envelope.Sig): Boolean {
        val key = keys[sig.key] ?: return false
        return runCatching {
            Signature.getInstance("SHA256withECDSA").run {
                initVerify(KeyFactory.getInstance("EC").generatePublic(X509EncodedKeySpec(Base64.getDecoder().decode(key))))
                update(CONTEXT)
                update(payload)
                verify(Base64.getDecoder().decode(sig.sig))
            }
        }.getOrDefault(false)
    }

    private inline fun <T> parse(block: () -> T): T = try {
        block()
    } catch (e: IllegalArgumentException) { // SerializationException is one too
        throw CatalogException(CatalogException.Reason.MALFORMED, e.message ?: "malformed")
    }

    @Serializable
    private data class Head(val schema: Int, val sequence: Long)

    companion object {
        /** Signed together with the payload, so a signature made for something else can never pass as a catalog. */
        val CONTEXT = "recomp-store-catalog-v1\n".toByteArray()
        val json = Json { ignoreUnknownKeys = true }

        private val PACKAGE = Regex("[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z][A-Za-z0-9_]*)+")
        private val SHA = Regex("[0-9a-f]{64}")

        fun valid(app: App): Boolean = with(app) {
            id.isNotBlank() && name.isNotBlank() && PACKAGE.matches(packageName) &&
                signers.isNotEmpty() && signers.all(SHA::matches) &&
                SHA.matches(release.sha256) && release.versionCode > 0 && release.files.isNotEmpty() &&
                release.files.all { it.size > 0 && it.url.startsWith("https://") } &&
                (listOfNotNull(icon, banner) + screenshots).all {
                    SHA.matches(it.sha256) && it.url.startsWith("https://") && it.size in 1..MAX_IMAGE
                }
        }

        const val MAX_IMAGE = 8L * 1024 * 1024
        const val MAX_CATALOG = 4L * 1024 * 1024
    }
}
