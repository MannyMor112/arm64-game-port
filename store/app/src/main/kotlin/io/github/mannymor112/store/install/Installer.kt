package io.github.mannymor112.store.install

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.content.pm.PackageManager
import android.os.Build
import android.os.PowerManager
import android.util.Log
import androidx.core.content.IntentCompat
import androidx.core.content.getSystemService
import androidx.core.content.pm.PackageInfoCompat
import io.github.mannymor112.store.Graph
import io.github.mannymor112.store.Phone
import io.github.mannymor112.store.TAG
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.Failure
import io.github.mannymor112.store.core.Phase
import io.github.mannymor112.store.core.Task
import io.github.mannymor112.store.graph
import java.io.File
import java.io.IOException
import java.util.concurrent.ConcurrentHashMap
import kotlinx.coroutines.launch

class WrongApp(message: String) : IOException(message)

/** Hands checked APKs to Android's PackageInstaller and follows the result. */
class Installer(private val graph: Graph) {
    private val context get() = graph.app
    private val packageInstaller get() = context.packageManager.packageInstaller
    private val questions = ConcurrentHashMap<String, Intent>()

    /** Sessions this process gave up. Android still reports them as "aborted", which must not touch the task that follows. */
    private val dropped = ConcurrentHashMap.newKeySet<Int>()

    val directory = File(context.noBackupFilesDir, "downloads")

    /** Named by its hash, so a new release never continues the file of an old one. */
    fun partial(app: App) = File(directory, "${app.packageName}-${app.release.versionCode}-${app.release.sha256.take(12)}.apk")

    fun question(packageName: String): Intent? = questions[packageName]

    /**
     * The hash from the signed catalog already pins every byte. This catches a mistake of the publisher: an APK that is not
     * the app the page describes.
     */
    fun check(app: App, file: File) {
        val info = context.packageManager.getPackageArchiveInfo(file.path, PackageManager.GET_SIGNING_CERTIFICATES)
            ?: throw WrongApp("not an APK this Android can read")
        if (info.packageName != app.packageName) throw WrongApp("package ${info.packageName}")
        if (PackageInfoCompat.getLongVersionCode(info) != app.release.versionCode) throw WrongApp("version ${info.versionName}")
        val signers = Phone.signers(info) // some Android versions do not fill this in for files
        if (signers.isNotEmpty() && signers.none(app.signers::contains)) throw WrongApp("signer $signers")
    }

    fun inProgress(packageName: String) = sessions(packageName).isNotEmpty()

    private fun sessions(packageName: String) = packageInstaller.mySessions.filter { it.appPackageName == packageName }

    fun abandon(packageName: String) {
        questions.remove(packageName)
        for (session in sessions(packageName)) {
            dropped += session.sessionId
            try {
                packageInstaller.abandonSession(session.sessionId)
            } catch (e: SecurityException) {
                Log.i(TAG, "session ${session.sessionId}: $e") // already finished
            }
        }
    }

    /** True when an update can go in now without closing a game that is being played. */
    fun quietMoment(): Boolean =
        Build.VERSION.SDK_INT >= 34 || context.getSystemService<PowerManager>()?.isInteractive == false

    /** Copies the APK into a session and commits it. The outcome arrives in [InstallReceiver]. */
    fun install(app: App, file: File, auto: Boolean, tick: (Long) -> Unit) {
        abandon(app.packageName)
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
            setAppPackageName(app.packageName)
            setAppLabel(app.name)
            setSize(file.length())
            setInstallReason(if (auto) PackageManager.INSTALL_REASON_UNKNOWN else PackageManager.INSTALL_REASON_USER)
            if (Build.VERSION.SDK_INT >= 31) setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED)
            if (Build.VERSION.SDK_INT >= 33) setPackageSource(PackageInstaller.PACKAGE_SOURCE_STORE)
        }
        val id = packageInstaller.createSession(params)
        try {
            packageInstaller.openSession(id).use { session ->
                session.openWrite("base.apk", 0, file.length()).use { out ->
                    file.inputStream().use { input ->
                        val buffer = ByteArray(1 shl 17)
                        var done = 0L
                        while (true) {
                            val n = input.read(buffer)
                            if (n < 0) break
                            out.write(buffer, 0, n)
                            done += n
                            tick(done)
                        }
                    }
                    session.fsync(out)
                }
                if (!auto || !commitWhenIdle(id, app)) session.commit(result(id, app, auto).intentSender)
            }
        } catch (e: Throwable) {
            dropped += id
            runCatching { packageInstaller.abandonSession(id) }
            throw e
        }
    }

    /** Android 14 can wait by itself until the game is not in use. False when it refuses, e.g. for the store's own update. */
    private fun commitWhenIdle(id: Int, app: App): Boolean {
        if (Build.VERSION.SDK_INT < 34) return false
        // This can take hours. Until then the page offers to finish now, instead of showing "Installing" all evening.
        graph.tasks.put(Task(app.packageName, app.release.versionCode, Phase.READY, auto = true))
        return try {
            packageInstaller.commitSessionAfterInstallConstraintsAreMet(
                id, result(id, app, auto = true).intentSender, PackageInstaller.InstallConstraints.GENTLE_UPDATE, IDLE_TIMEOUT,
            )
            true
        } catch (e: RuntimeException) {
            Log.i(TAG, "no gentle update for ${app.packageName}: $e")
            false
        }
    }

    private fun result(id: Int, app: App, auto: Boolean): PendingIntent {
        val intent = Intent(context, InstallReceiver::class.java)
            .setAction("result.$id")
            .putExtra(InstallReceiver.PACKAGE, app.packageName)
            .putExtra(InstallReceiver.VERSION, app.release.versionCode)
            .putExtra(InstallReceiver.AUTO, auto)
            .putExtra(InstallReceiver.SESSION, id)
        // Mutable: Android fills in the status. The intent is explicit, so nobody else can receive it.
        val mutable = if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0
        return PendingIntent.getBroadcast(context, id, intent, PendingIntent.FLAG_UPDATE_CURRENT or mutable)
    }

    fun onResult(intent: Intent) {
        val packageName = intent.getStringExtra(InstallReceiver.PACKAGE) ?: return
        val version = intent.getLongExtra(InstallReceiver.VERSION, 0)
        val auto = intent.getBooleanExtra(InstallReceiver.AUTO, false)
        val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)
        Log.i(TAG, "$packageName $version: status $status ${intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE)}")
        if (status != PackageInstaller.STATUS_SUCCESS && dropped.contains(intent.getIntExtra(InstallReceiver.SESSION, -1))) return
        val app = graph.catalog.find(packageName)
        val name = app?.name ?: packageName
        fun task(phase: Phase, failure: Failure? = null) = Task(packageName, version, phase, failure = failure, auto = auto)

        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            val question = IntentCompat.getParcelableExtra(intent, Intent.EXTRA_INTENT, Intent::class.java) ?: return
            questions[packageName] = question
            graph.tasks.put(task(Phase.CONFIRM))
            if (graph.visible && !auto) {
                context.startActivity(question.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            } else {
                graph.notifier.confirm(packageName, name, question)
            }
            return
        }
        questions.remove(packageName)
        when (status) {
            PackageInstaller.STATUS_SUCCESS -> {
                graph.tasks.remove(packageName)
                directory.listFiles()?.filter { it.name.startsWith("$packageName-") }?.forEach { it.delete() }
                graph.phone.refresh(graph.catalog.current())
                if (graph.visible) graph.notifier.clear(packageName) else graph.notifier.installed(packageName, name)
            }
            // "Cancel" in Android's question, or the game stayed in use: the checked file waits for another tap.
            PackageInstaller.STATUS_FAILURE_ABORTED, PackageInstaller.STATUS_FAILURE_TIMEOUT -> {
                graph.tasks.put(task(Phase.READY))
                graph.notifier.clear(packageName)
            }
            else -> {
                graph.tasks.put(task(Phase.FAILED, failure(status)))
                if (!graph.visible) graph.notifier.failed(packageName, name)
            }
        }
    }

    companion object {
        const val IDLE_TIMEOUT = 6L * 60 * 60 * 1000

        fun failure(status: Int) = when (status) {
            PackageInstaller.STATUS_FAILURE_BLOCKED -> Failure.BLOCKED
            PackageInstaller.STATUS_FAILURE_CONFLICT -> Failure.CONFLICT
            PackageInstaller.STATUS_FAILURE_INCOMPATIBLE -> Failure.INCOMPATIBLE
            PackageInstaller.STATUS_FAILURE_INVALID -> Failure.INVALID
            PackageInstaller.STATUS_FAILURE_STORAGE -> Failure.SPACE
            else -> Failure.OTHER
        }
    }
}

class InstallReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val graph = context.graph
        val pending = goAsync()
        graph.scope.launch {
            try {
                graph.catalog.load() // the process may have been started just for this
                graph.installer.onResult(intent)
            } finally {
                pending?.finish()
            }
        }
    }

    companion object {
        const val PACKAGE = "package"
        const val VERSION = "version"
        const val AUTO = "auto"
        const val SESSION = "session"
    }
}

/** The store itself was updated: the old process, and its result receiver, are gone. */
class SelfUpdatedReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action != Intent.ACTION_MY_PACKAGE_REPLACED) return
        val graph = context.graph
        graph.tasks.remove(context.packageName)
        graph.installer.directory.listFiles()?.filter { it.name.startsWith("${context.packageName}-") }?.forEach { it.delete() }
    }
}
