package io.github.mannymor112.store

import io.github.mannymor112.store.core.*
import kotlinx.coroutines.*
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.*
import okio.Buffer
import org.junit.*
import org.junit.Assert.*
import org.junit.rules.TemporaryFolder
import java.io.File
import java.util.concurrent.TimeUnit

class DownloaderTest {
    @get:Rule val temp = TemporaryFolder()
    private val server = MockWebServer()
    private val content = ByteArray(300_000) { (it * 31 + it / 256).toByte() }
    private val delays = mutableListOf<Int>()
    private val downloader = Downloader(OkHttpClient.Builder().readTimeout(2, TimeUnit.SECONDS).build(), { delays += it })
    private val dest get() = File(temp.root, "d/x.apk")

    @After fun stop() = server.shutdown()

    private fun part(size: Int = content.size, path: String = "/a") = Part(server.url(path).toString(), size.toLong())
    private fun get(vararg parts: Part) = runBlocking { downloader.download(parts.toList(), dest) {} }
    private fun body(from: Int = 0, to: Int = content.size) = Buffer().write(content, from, to - from)

    /** A server that knows ranges, like GitHub's. */
    private fun ranges(files: Map<String, ByteArray>) = object : Dispatcher() {
        override fun dispatch(request: RecordedRequest): MockResponse {
            val data = files[request.path] ?: return MockResponse().setResponseCode(404)
            val from = request.getHeader("Range")?.removePrefix("bytes=")?.removeSuffix("-")?.toInt() ?: return MockResponse().setBody(Buffer().write(data))
            return MockResponse().setResponseCode(206).setHeader("Content-Range", "bytes $from-${data.size - 1}/${data.size}").setBody(Buffer().write(data, from, data.size - from))
        }
    }

    @Test fun plain() {
        server.enqueue(MockResponse().setBody(body()))
        get(part())
        assertArrayEquals(content, dest.readBytes())
        assertEquals(content.sha256(), dest.sha256())
    }

    @Test fun continuesAfterTheProcessDied() {
        server.dispatcher = ranges(mapOf("/a" to content))
        dest.parentFile!!.mkdirs(); dest.writeBytes(content.copyOf(123_456))
        get(part())
        assertEquals("bytes=123456-", server.takeRequest().getHeader("Range"))
        assertArrayEquals(content, dest.readBytes())
    }

    @Test fun continuesAfterADroppedConnection() {
        server.enqueue(MockResponse().setBody(body()).setSocketPolicy(SocketPolicy.DISCONNECT_DURING_RESPONSE_BODY))
        server.enqueue(MockResponse().setResponseCode(503))
        server.enqueue(MockResponse().setBody(body())) // this time without range support
        get(part())
        assertArrayEquals(content, dest.readBytes())
    }

    @Test fun joinsPartsAndResumesInTheMiddleOfTheSecond() {
        server.dispatcher = ranges(mapOf("/a" to content.copyOf(100_000), "/b" to content.copyOfRange(100_000, 300_000)))
        dest.parentFile!!.mkdirs(); dest.writeBytes(content.copyOf(150_000))
        get(part(100_000, "/a"), part(200_000, "/b"))
        assertEquals(1, server.requestCount)
        assertEquals("bytes=50000-", server.takeRequest().getHeader("Range"))
        assertArrayEquals(content, dest.readBytes())
    }

    @Test fun aFinishedFileIsNotFetchedAgain() {
        dest.parentFile!!.mkdirs(); dest.writeBytes(content)
        get(part())
        assertEquals(0, server.requestCount)
    }

    @Test fun refusesMoreThanPromised() {
        server.enqueue(MockResponse().setBody(body()))
        assertThrows(CorruptFile::class.java) { get(part(1000)) }
        assertTrue(dest.length() <= 1000)
    }

    @Test fun refusesAWrongRange() {
        dest.parentFile!!.mkdirs(); dest.writeBytes(content.copyOf(10))
        server.enqueue(MockResponse().setResponseCode(206).setHeader("Content-Range", "bytes 0-9/10").setBody("0123456789"))
        assertThrows(CorruptFile::class.java) { get(part()) }
    }

    @Test fun aMissingFileFailsAtOnceAndABadServerAfterSomeTries() {
        server.enqueue(MockResponse().setResponseCode(404))
        assertEquals(404, assertThrows(HttpFailure::class.java) { get(part()) }.code)
        repeat(Downloader.ATTEMPTS) { server.enqueue(MockResponse().setResponseCode(500)) }
        assertEquals(500, assertThrows(HttpFailure::class.java) { get(part()) }.code)
        assertEquals(1 + Downloader.ATTEMPTS, server.requestCount)
        assertEquals(listOf(1, 2, 3, 4), delays)
    }

    @Test fun cancelStopsAStalledDownloadQuickly() = runBlocking {
        server.enqueue(MockResponse().setBody(body()).throttleBody(1000, 1, TimeUnit.SECONDS))
        val slow = Downloader(OkHttpClient())
        val job = launch(Dispatchers.IO) { slow.download(listOf(part()), dest) {} }
        while (dest.length() == 0L) delay(20)
        val start = System.nanoTime()
        job.cancelAndJoin()
        assertTrue((System.nanoTime() - start) / 1e6 < 900)
        assertTrue("the partial file stays", dest.length() > 0)
    }

    @Test fun smallFilesAreBounded() {
        server.enqueue(MockResponse().setBody(body()))
        assertThrows(CorruptFile::class.java) { runBlocking { downloader.bytes(server.url("/a").toString(), 1000) } }
        server.enqueue(MockResponse().setBody("ok"))
        assertEquals("ok", runBlocking { downloader.bytes(server.url("/a").toString(), 1000) }.decodeToString())
    }
}
