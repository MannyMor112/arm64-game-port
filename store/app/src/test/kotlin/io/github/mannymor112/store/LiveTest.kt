package io.github.mannymor112.store

import io.github.mannymor112.store.core.CatalogReader
import io.github.mannymor112.store.core.Config
import io.github.mannymor112.store.core.Downloader
import io.github.mannymor112.store.core.sha256
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.File

/** Against the real servers, by hand: -Dstore.live=APK, a copy of the first game's APK that lacks its end. It is completed in place. */
class LiveTest {
    private val path = System.getProperty("store.live")

    @Test fun theRealListAndAResumedDownload() = runBlocking {
        assumeTrue(path != null)
        val downloader = Downloader(Downloader.client())
        for (url in Config.CATALOG_URLS) {
            val catalog = CatalogReader().read(downloader.bytes(url, CatalogReader.MAX_CATALOG))
            println("$url: catalog ${catalog.sequence}")
            for (picture in catalog.games.flatMap { it.screenshots + listOfNotNull(it.icon, it.banner) }) {
                assertEquals(picture.url, picture.sha256, downloader.bytes(picture.url, picture.size).sha256())
            }
        }
        val release = CatalogReader().read(downloader.bytes(Config.CATALOG_URLS[0], CatalogReader.MAX_CATALOG)).games.first().release
        val file = File(path!!)
        println("resuming at ${file.length()} of ${release.size}")
        downloader.download(release.files, file) {}
        assertEquals(release.sha256, file.sha256())
    }
}
