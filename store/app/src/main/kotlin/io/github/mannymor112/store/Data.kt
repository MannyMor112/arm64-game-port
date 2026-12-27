package io.github.mannymor112.store

import android.content.Context
import android.content.pm.PackageInfo
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Build
import android.util.AtomicFile
import android.util.Log
import android.util.LruCache
import androidx.core.content.edit
import androidx.core.content.pm.PackageInfoCompat
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.Asset
import io.github.mannymor112.store.core.Catalog
import io.github.mannymor112.store.core.CatalogException
import io.github.mannymor112.store.core.CatalogReader
import io.github.mannymor112.store.core.Device
import io.github.mannymor112.store.core.Downloader
import io.github.mannymor112.store.core.Installed
import io.github.mannymor112.store.core.Phase
import io.github.mannymor112.store.core.Task
import io.github.mannymor112.store.core.sha256
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import java.io.File
import java.io.IOException

const val TAG = "RecompStore"

class Settings(context: Context) {
    private val prefs = context.getSharedPreferences("settings", Context.MODE_PRIVATE)

    data class Values(val autoUpdate: Boolean, val wifiOnly: Boolean, val newGames: Boolean)

    private val state = MutableStateFlow(read())
    val values: StateFlow<Values> = state.asStateFlow()

    private fun read() = Values(
        prefs.getBoolean("autoUpdate", true), prefs.getBoolean("wifiOnly", true), prefs.getBoolean("newGames", true),
    )

    fun set(values: Values) {
        prefs.edit {
            putBoolean("autoUpdate", values.autoUpdate).putBoolean("wifiOnly", values.wifiOnly).putBoolean("newGames", values.newGames)
        }
        state.value = values
    }

    var lastCheck: Long
        get() = prefs.getLong("lastCheck", 0)
        set(v) = prefs.edit { putLong("lastCheck", v) }

    /** Games the user has been told about; null before the first catalog, when nothing counts as new. */
    var knownGames: Set<String>?
        get() = prefs.getStringSet("knownGames", null)?.toSet()
        set(v) = prefs.edit { putStringSet("knownGames", v) }

    /** "package:version" of updates already announced. */
    var announced: Set<String>
        get() = prefs.getStringSet("announced", emptySet())!!.toSet()
        set(v) = prefs.edit { putStringSet("announced", v) }

    var askedForNotifications: Boolean
        get() = prefs.getBoolean("askedForNotifications", false)
        set(v) = prefs.edit { putBoolean("askedForNotifications", v) }
}

/** The newest valid catalog. It is kept on disk, so the store also opens without a network. */
class CatalogRepository(
    context: Context,
    private val reader: CatalogReader,
    private val downloader: Downloader,
    private val urls: List<String>,
) {
    enum class Problem { OFFLINE, UNTRUSTED, STORE_TOO_OLD }

    data class State(
        val catalog: Catalog? = null,
        val loading: Boolean = true,
        val problem: Problem? = null,
    )

    private val file = AtomicFile(File(context.filesDir, "catalog.json"))
    private val lock = Mutex()
    private val state = MutableStateFlow(State())
    val flow: StateFlow<State> = state.asStateFlow()

    fun current(): Catalog? = state.value.catalog

    fun find(packageName: String): App? = current()?.let { c -> (c.games + listOfNotNull(c.store)).find { it.packageName == packageName } }

    /** Reads the saved catalog. Its signature is checked again: the file could be damaged. */
    suspend fun load() = lock.withLock { loadLocked() }

    private suspend fun loadLocked() = withContext(Dispatchers.IO) {
        if (state.value.catalog != null) return@withContext
        val saved = runCatching { reader.read(file.readFully()) }.getOrNull()
        state.update { State(saved, loading = false) }
    }

    /** True when a valid catalog arrived, also when it is the one already known. */
    suspend fun refresh(): Boolean = lock.withLock {
        loadLocked()
        state.update { it.copy(loading = true) }
        var problem = Problem.OFFLINE
        try {
            for (url in urls) {
                try {
                    val bytes = downloader.bytes(url, CatalogReader.MAX_CATALOG)
                    val catalog = withContext(Dispatchers.Default) { reader.read(bytes, state.value.catalog?.sequence ?: 0) }
                    withContext(Dispatchers.IO) {
                        val out = file.startWrite()
                        try {
                            out.write(bytes)
                            file.finishWrite(out)
                        } catch (e: IOException) {
                            file.failWrite(out)
                            Log.w(TAG, "catalog not saved", e)
                        }
                    }
                    state.value = State(catalog, loading = false)
                    return true
                } catch (e: IOException) {
                    Log.i(TAG, "catalog from $url: $e")
                } catch (e: CatalogException) {
                    Log.w(TAG, "catalog from $url refused: ${e.reason} ${e.message}")
                    when (e.reason) {
                        CatalogException.Reason.TOO_NEW -> problem = Problem.STORE_TOO_OLD
                        CatalogException.Reason.BAD_SIGNATURE -> if (problem != Problem.STORE_TOO_OLD) problem = Problem.UNTRUSTED
                        // An old copy in a cache, or a captive portal's login page: like being offline.
                        else -> Unit
                    }
                }
            }
            state.update { it.copy(loading = false, problem = problem) }
            return false
        } finally {
            state.update { it.copy(loading = false) } // also when cancelled
        }
    }
}

/** What is installed on this phone, limited to the packages of the catalog. */
class Phone(private val context: Context) {
    val device = Device(Build.VERSION.SDK_INT, Build.SUPPORTED_ABIS.toList())
    private val state = MutableStateFlow<Map<String, Installed>>(emptyMap())
    val installed: StateFlow<Map<String, Installed>> = state.asStateFlow()

    fun refresh(catalog: Catalog?) {
        val names = catalog?.let { c -> c.games.map { it.packageName } + listOfNotNull(c.store?.packageName) } ?: return
        state.value = names.mapNotNull { name -> query(name)?.let { name to it } }.toMap()
    }

    fun query(packageName: String): Installed? {
        val pm = context.packageManager
        val info = try {
            pm.getPackageInfo(packageName, PackageManager.GET_SIGNING_CERTIFICATES)
        } catch (_: PackageManager.NameNotFoundException) {
            return null
        }
        return Installed(PackageInfoCompat.getLongVersionCode(info), info.versionName ?: "", signers(info), installer(packageName) == context.packageName)
    }

    private fun installer(packageName: String): String? = runCatching {
        if (Build.VERSION.SDK_INT >= 30) {
            context.packageManager.getInstallSourceInfo(packageName).installingPackageName
        } else {
            @Suppress("DEPRECATION") context.packageManager.getInstallerPackageName(packageName)
        }
    }.getOrNull()

    companion object {
        fun signers(info: PackageInfo): Set<String> {
            val signing = info.signingInfo ?: return emptySet()
            val current = if (signing.hasMultipleSigners()) signing.apkContentsSigners else signing.signingCertificateHistory?.takeLast(1)?.toTypedArray()
            return current.orEmpty().map { it.toByteArray().sha256() }.toSet()
        }
    }
}

/** Downloads and installations under way. Survives the process, so that a killed store does not forget a 900 MB download. */
class Tasks(context: Context) {
    private val file = AtomicFile(File(context.filesDir, "tasks.json"))
    private val state = MutableStateFlow(
        runCatching { Json.decodeFromString<List<Task>>(file.readFully().decodeToString()) }.getOrDefault(emptyList()).associateBy { it.packageName },
    )
    val flow: StateFlow<Map<String, Task>> = state.asStateFlow()

    operator fun get(packageName: String): Task? = state.value[packageName]

    @Synchronized
    fun put(task: Task) {
        val old = state.value[task.packageName]
        state.update { it + (task.packageName to task) }
        // Progress alone is not worth a write: the length of the partial file says it better.
        if (old?.phase != task.phase || old.versionCode != task.versionCode) save()
    }

    /** For the worker: a task that was cancelled meanwhile does not come back. */
    @Synchronized
    fun update(task: Task) {
        if (task.packageName in state.value) put(task)
    }

    @Synchronized
    fun remove(packageName: String) {
        if (packageName !in state.value) return
        state.update { it - packageName }
        save()
    }

    private fun save() {
        val out = try { file.startWrite() } catch (e: IOException) { Log.w(TAG, "tasks not saved", e); return }
        try {
            out.write(Json.encodeToString(state.value.values.toList()).toByteArray())
            file.finishWrite(out)
        } catch (e: IOException) {
            file.failWrite(out)
            Log.w(TAG, "tasks not saved", e)
        }
    }
}

val Phase.running: Boolean get() = this == Phase.QUEUED || this == Phase.DOWNLOADING || this == Phase.VERIFYING || this == Phase.INSTALLING

/** Icons and screenshots, named by their hash: what the signed catalog did not promise is not shown. */
class Images(context: Context, private val downloader: Downloader) {
    private val dir = File(context.cacheDir, "images")
    private val memory = object : LruCache<String, Bitmap>((Runtime.getRuntime().maxMemory() / 8).toInt()) {
        override fun sizeOf(key: String, value: Bitmap) = value.allocationByteCount
    }

    fun cached(asset: Asset, maxWidth: Int): Bitmap? = memory["${asset.sha256}@$maxWidth"]

    suspend fun load(asset: Asset, maxWidth: Int): Bitmap? {
        cached(asset, maxWidth)?.let { return it }
        return withContext(Dispatchers.IO) {
            try {
                val file = File(dir, asset.sha256)
                var bytes = if (file.exists()) file.readBytes() else null
                if (bytes == null || bytes.sha256() != asset.sha256) {
                    bytes = downloader.bytes(asset.url, asset.size)
                    if (bytes.sha256() != asset.sha256) throw IOException("wrong hash for ${asset.url}")
                    dir.mkdirs()
                    val temp = File.createTempFile("image", null, dir)
                    temp.writeBytes(bytes)
                    temp.renameTo(file)
                }
                decode(bytes, maxWidth)?.also { memory.put("${asset.sha256}@$maxWidth", it) }
            } catch (e: CancellationException) {
                throw e
            } catch (e: IOException) {
                Log.i(TAG, "image: $e")
                null
            }
        }
    }

    private fun decode(bytes: ByteArray, maxWidth: Int): Bitmap? {
        val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
        var sample = 1
        while (options.outWidth / (sample * 2) >= maxWidth) sample *= 2
        return BitmapFactory.decodeByteArray(bytes, 0, bytes.size, BitmapFactory.Options().apply { inSampleSize = sample })
    }
}
