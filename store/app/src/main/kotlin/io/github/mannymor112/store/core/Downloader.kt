package io.github.mannymor112.store.core

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import okhttp3.Call
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.io.RandomAccessFile
import java.security.MessageDigest
import java.util.concurrent.TimeUnit

/** The server answered, and asking again will not help. */
class HttpFailure(val code: Int) : IOException("HTTP $code")

/** The bytes are not the ones the catalog promises. */
class CorruptFile(message: String) : IOException(message)

/**
 * Downloads the parts of one file into [dest], one after the other. Whatever is already in [dest] is kept and continued, also
 * after the process was killed. The caller checks the hash of the whole file.
 */
class Downloader(
    private val http: OkHttpClient,
    private val retryDelay: suspend (attempt: Int) -> Unit = { delay(1000L shl it.coerceAtMost(5)) },
) {
    suspend fun download(parts: List<Part>, dest: File, onProgress: (done: Long) -> Unit) = withContext(Dispatchers.IO) {
        dest.parentFile?.mkdirs()
        if (dest.length() > parts.sumOf { it.size }) dest.delete()
        onProgress(dest.length())
        var start = 0L
        for (part in parts) {
            var failures = 0
            while (dest.length() < start + part.size) {
                val before = dest.length()
                try {
                    fetch(part, start, dest, onProgress)
                } catch (e: CorruptFile) {
                    throw e
                } catch (e: IOException) {
                    ensureActive()
                    if (e is HttpFailure && e.code !in RETRYABLE) throw e
                    failures = if (dest.length() > before) 1 else failures + 1 // progress resets the count
                    if (failures >= ATTEMPTS) throw e
                    retryDelay(failures)
                }
            }
            start += part.size
        }
    }

    private suspend fun fetch(part: Part, start: Long, dest: File, onProgress: (Long) -> Unit) {
        val have = dest.length() - start
        val request = Request.Builder().url(part.url).header("Accept-Encoding", "identity")
        if (have > 0) request.header("Range", "bytes=$have-")
        http.newCall(request.build()).cancellable { response ->
            when {
                response.code == 206 -> {
                    val from = response.header("Content-Range")?.let { RANGE.find(it)?.groupValues?.get(1)?.toLongOrNull() }
                    if (from != have) throw CorruptFile("server sent range from $from, asked for $have")
                }
                response.code == 200 -> truncate(dest, start) // no range support: this part starts over
                response.code == 416 -> {
                    truncate(dest, start)
                    throw IOException("range refused, starting over")
                }
                else -> throw HttpFailure(response.code)
            }
            val body = response.body ?: throw IOException("no body")
            var position = dest.length()
            FileOutputStream(dest, true).use { out ->
                body.byteStream().use { input ->
                    val buffer = ByteArray(1 shl 16)
                    while (true) {
                        val n = input.read(buffer)
                        if (n < 0) break
                        if (position + n > start + part.size) throw CorruptFile("more data than the catalog promises")
                        out.write(buffer, 0, n)
                        position += n
                        onProgress(position)
                    }
                }
            }
            if (position < start + part.size) throw IOException("connection closed early")
        }
    }

    private fun truncate(file: File, size: Long) {
        if (file.length() > size) RandomAccessFile(file, "rw").use { it.setLength(size) }
    }

    /** Small files (catalog, images), bounded so that a wrong server cannot fill the memory. */
    suspend fun bytes(url: String, limit: Long): ByteArray = withContext(Dispatchers.IO) {
        http.newCall(Request.Builder().url(url).header("Cache-Control", "no-cache").build()).cancellable { response ->
            if (!response.isSuccessful) throw HttpFailure(response.code)
            response.body!!.byteStream().readAtMost(limit)
        }
    }

    companion object {
        const val ATTEMPTS = 5
        private val RETRYABLE = setOf(408, 425, 429, 500, 502, 503, 504)
        private val RANGE = Regex("bytes (\\d+)-")

        fun client(): OkHttpClient = OkHttpClient.Builder()
            .connectTimeout(20, TimeUnit.SECONDS)
            .readTimeout(30, TimeUnit.SECONDS)
            .followSslRedirects(false) // GitHub redirects to its storage host, but never down to plain http
            .build()
    }
}

/** Runs the call and closes its socket as soon as the coroutine is cancelled, so that "Cancel" does not wait for a timeout. */
private suspend fun <T> Call.cancellable(block: (Response) -> T): T = coroutineScope {
    val watcher = launch {
        try {
            awaitCancellation()
        } finally {
            cancel()
        }
    }
    try {
        execute().use(block)
    } catch (e: IOException) {
        ensureActive()
        throw e
    } finally {
        watcher.cancel()
    }
}

private fun InputStream.readAtMost(limit: Long): ByteArray {
    val out = java.io.ByteArrayOutputStream()
    val buffer = ByteArray(8192)
    while (true) {
        val n = read(buffer)
        if (n < 0) return out.toByteArray()
        out.write(buffer, 0, n)
        if (out.size() > limit) throw CorruptFile("larger than $limit bytes")
    }
}

fun ByteArray.sha256(): String = MessageDigest.getInstance("SHA-256").digest(this).hex()

fun ByteArray.hex(): String = joinToString("") { "%02x".format(it) }

/** [tick] is called for every block and may throw to stop. */
fun File.sha256(tick: (done: Long) -> Unit = {}): String {
    val digest = MessageDigest.getInstance("SHA-256")
    inputStream().use { input ->
        val buffer = ByteArray(1 shl 17)
        var done = 0L
        while (true) {
            val n = input.read(buffer)
            if (n < 0) break
            digest.update(buffer, 0, n)
            done += n
            tick(done)
        }
    }
    return digest.digest().hex()
}
