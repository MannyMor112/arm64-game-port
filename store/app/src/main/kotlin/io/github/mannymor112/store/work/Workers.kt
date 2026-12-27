package io.github.mannymor112.store.work

import android.content.Context
import android.content.pm.ServiceInfo
import android.os.storage.StorageManager
import android.util.Log
import androidx.core.content.getSystemService
import androidx.work.BackoffPolicy
import androidx.work.Constraints
import androidx.work.CoroutineWorker
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.ExistingWorkPolicy
import androidx.work.ForegroundInfo
import androidx.work.NetworkType
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.WorkerParameters
import androidx.work.workDataOf
import io.github.mannymor112.store.Notifier
import io.github.mannymor112.store.TAG
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.AutoAction
import io.github.mannymor112.store.core.CorruptFile
import io.github.mannymor112.store.core.Failure
import io.github.mannymor112.store.core.HttpFailure
import io.github.mannymor112.store.core.Phase
import io.github.mannymor112.store.core.Task
import io.github.mannymor112.store.core.autoAction
import io.github.mannymor112.store.core.sha256
import io.github.mannymor112.store.core.signerFits
import io.github.mannymor112.store.core.spaceNeeded
import io.github.mannymor112.store.core.unsupported
import io.github.mannymor112.store.BuildConfig
import io.github.mannymor112.store.graph
import io.github.mannymor112.store.install.WrongApp
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.io.File
import java.io.IOException
import java.util.concurrent.TimeUnit
import kotlin.coroutines.coroutineContext

/**
 * Downloads, checks and installs one app. Android may stop it at any time; the next run continues the partial file.
 * Started by a tap it runs as a foreground service, started by the background check in slices of ten minutes.
 */
class DownloadWorker(context: Context, params: WorkerParameters) : CoroutineWorker(context, params) {
    private val graph = context.graph
    private val packageName = inputData.getString(PACKAGE)!!
    private val auto = inputData.getBoolean(AUTO, false)
    private var lastTick = 0L
    private var lastNotification = 0L
    private var foreground = false

    override suspend fun getForegroundInfo(): ForegroundInfo {
        graph.catalog.load()
        val app = graph.catalog.find(packageName) ?: error("$packageName is not in the catalog")
        return foreground(app)
    }

    private fun foreground(app: App) = ForegroundInfo(
        Notifier.PROGRESS_ID, graph.notifier.progress(app, Phase.QUEUED, 0, 0), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC,
    )

    override suspend fun doWork(): Result {
        graph.catalog.load()
        val app = graph.catalog.find(packageName) ?: run { graph.tasks.remove(packageName); return Result.failure() }
        if (graph.tasks[packageName] == null) return Result.failure() // cancelled
        if (!auto) {
            try {
                setForeground(foreground(app))
                foreground = true
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) { // a retry in the background may not start a service: it goes on without one
                Log.i(TAG, "no foreground service: $e")
            }
        }
        return ONE_AT_A_TIME.withLock { run(app) }
    }

    private suspend fun run(app: App): Result {
        val file = graph.installer.partial(app)
        return try {
            preflight(app, file)?.let { return fail(app, it) }
            graph.downloader.download(app.release.files, file) { report(app, Phase.DOWNLOADING, it) }
            withContext(Dispatchers.IO) {
                val context = coroutineContext
                report(app, Phase.VERIFYING, 0, force = true)
                val hash = file.sha256 { context.ensureActive(); report(app, Phase.VERIFYING, it) }
                if (hash != app.release.sha256) throw CorruptFile("hash $hash")
                graph.installer.check(app, file)
                if (auto && !graph.installer.quietMoment()) {
                    graph.tasks.put(Task(packageName, app.release.versionCode, Phase.READY, auto = true))
                    graph.notifier.updates(listOf(app))
                    return@withContext
                }
                report(app, Phase.INSTALLING, 0, force = true)
                graph.installer.install(app, file, auto) { context.ensureActive(); report(app, Phase.INSTALLING, it) }
            }
            Result.success()
        } catch (e: CancellationException) {
            throw e
        } catch (e: HttpFailure) {
            fail(app, if (e.code == 404 || e.code == 410) Failure.GONE else Failure.SERVER)
        } catch (e: CorruptFile) {
            Log.w(TAG, "$packageName: $e")
            file.delete()
            fail(app, Failure.CORRUPT)
        } catch (e: WrongApp) {
            Log.w(TAG, "$packageName: $e")
            file.delete()
            fail(app, Failure.WRONG_APP)
        } catch (e: IOException) {
            Log.w(TAG, "$packageName: $e")
            when {
                freeBytes(file) < MINIMUM_FREE -> fail(app, Failure.SPACE)
                // Waits for the network with growing pauses, then gives up and says so.
                runAttemptCount < MAX_ATTEMPTS -> { report(app, Phase.QUEUED, file.length(), force = true); Result.retry() }
                else -> fail(app, Failure.NETWORK)
            }
        } catch (e: RuntimeException) { // SecurityException, IllegalStateException of the package installer
            Log.w(TAG, packageName, e)
            fail(app, Failure.OTHER)
        }
    }

    private fun preflight(app: App, file: File): Failure? {
        val installed = graph.phone.query(packageName)
        return when {
            unsupported(app, graph.phone.device, BuildConfig.VERSION_CODE) != null -> Failure.INCOMPATIBLE
            !signerFits(app, installed) -> Failure.CONFLICT
            freeBytes(file) < spaceNeeded(app.release, file.length(), installed == null) -> Failure.SPACE
            else -> null
        }
    }

    /** What Android would let the store use, including caches of other apps it can clear. */
    private fun freeBytes(file: File): Long {
        val dir = (file.parentFile ?: applicationContext.filesDir).apply { mkdirs() }
        return try {
            val storage = applicationContext.getSystemService<StorageManager>()!!
            storage.getAllocatableBytes(storage.getUuidForPath(dir))
        } catch (_: Exception) {
            dir.usableSpace
        }
    }

    private fun report(app: App, phase: Phase, done: Long, force: Boolean = false) {
        val now = android.os.SystemClock.elapsedRealtime()
        if (!force && now - lastTick < 300) return
        if (isStopped) return
        lastTick = now
        graph.tasks.update(Task(packageName, app.release.versionCode, phase, done, app.release.size, auto = auto))
        if (foreground && now - lastNotification > 1000) {
            lastNotification = now
            graph.notifier.showProgress(app, phase, done, app.release.size)
        }
    }

    private fun fail(app: App, failure: Failure): Result {
        graph.tasks.update(Task(packageName, app.release.versionCode, Phase.FAILED, failure = failure, auto = auto))
        if (!graph.visible && !auto) graph.notifier.failed(packageName, app.name)
        return Result.failure()
    }

    companion object {
        private const val PACKAGE = "package"
        private const val AUTO = "auto"
        private const val MAX_ATTEMPTS = 8
        private const val MINIMUM_FREE = 32L * 1024 * 1024
        private val ONE_AT_A_TIME = Mutex()

        private fun name(packageName: String) = "download:$packageName"

        fun enqueue(context: Context, packageName: String, auto: Boolean, anyNetwork: Boolean) {
            val request = OneTimeWorkRequestBuilder<DownloadWorker>()
                .setInputData(workDataOf(PACKAGE to packageName, AUTO to auto))
                .setConstraints(
                    Constraints.Builder()
                        .setRequiredNetworkType(if (anyNetwork) NetworkType.CONNECTED else NetworkType.UNMETERED)
                        .setRequiresBatteryNotLow(auto).build(),
                )
                .setBackoffCriteria(BackoffPolicy.EXPONENTIAL, 15, TimeUnit.SECONDS)
                .build()
            WorkManager.getInstance(context).enqueueUniqueWork(name(packageName), ExistingWorkPolicy.REPLACE, request)
        }

        fun cancel(context: Context, packageName: String) {
            WorkManager.getInstance(context).cancelUniqueWork(name(packageName))
        }

        /** Blocking; not for the main thread. */
        fun active(context: Context, packageName: String): Boolean =
            WorkManager.getInstance(context).getWorkInfosForUniqueWork(name(packageName)).get().any { !it.state.isFinished }
    }
}

/** Twice a day: fetches the catalog, updates what may be updated silently and tells about the rest. */
class CheckWorker(context: Context, params: WorkerParameters) : CoroutineWorker(context, params) {
    override suspend fun doWork(): Result {
        val graph = applicationContext.graph
        if (!graph.catalog.refresh()) return if (runAttemptCount < 3) Result.retry() else Result.failure()
        graph.settings.lastCheck = System.currentTimeMillis()
        val catalog = graph.catalog.current() ?: return Result.success()
        graph.phone.refresh(catalog)
        withContext(Dispatchers.IO) { graph.actions.tidy() }
        val installed = graph.phone.installed.value
        val settings = graph.settings.values.value

        val tell = mutableListOf<App>()
        for (app in catalog.games + listOfNotNull(catalog.store)) {
            when (autoAction(app, installed[app.packageName], graph.tasks[app.packageName], graph.phone.device, BuildConfig.VERSION_CODE, settings.autoUpdate)) {
                AutoAction.INSTALL -> if (!(app == catalog.store && graph.visible)) { // not under the user's fingers
                    graph.actions.start(app, auto = true, anyNetwork = !settings.wifiOnly)
                }
                AutoAction.NOTIFY -> tell += app
                AutoAction.NOTHING -> Unit
            }
        }
        val keys = tell.map { "${it.packageName}:${it.release.versionCode}" }.toSet()
        val fresh = tell.filter { "${it.packageName}:${it.release.versionCode}" !in graph.settings.announced }
        if (fresh.isNotEmpty() && !graph.visible) graph.notifier.updates(tell)
        graph.settings.announced = keys

        val ids = catalog.games.map { it.id }.toSet()
        val known = graph.settings.knownGames
        if (known != null && settings.newGames && !graph.visible) {
            catalog.games.filter { it.id !in known }.takeIf { it.isNotEmpty() }?.let(graph.notifier::newGames)
        }
        graph.settings.knownGames = ids + known.orEmpty()
        return Result.success()
    }

    companion object {
        fun schedule(context: Context) {
            val request = PeriodicWorkRequestBuilder<CheckWorker>(12, TimeUnit.HOURS, 3, TimeUnit.HOURS)
                .setConstraints(Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).build())
                .build()
            WorkManager.getInstance(context).enqueueUniquePeriodicWork("check", ExistingPeriodicWorkPolicy.UPDATE, request)
        }
    }
}
