package io.github.mannymor112.store

import android.content.Intent
import android.net.Uri
import android.net.ConnectivityManager
import android.os.Build
import android.provider.Settings as AndroidSettings
import androidx.core.content.getSystemService
import androidx.core.net.toUri
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.Phase
import io.github.mannymor112.store.core.Task
import io.github.mannymor112.store.work.DownloadWorker
import java.io.File

/** What the user (or the background check) can do with an app. */
class Actions(private val graph: Graph) {
    private val context get() = graph.app

    fun canInstall(): Boolean = context.packageManager.canRequestPackageInstalls()

    fun installPermissionScreen(): Intent =
        Intent(AndroidSettings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, "package:${context.packageName}".toUri())

    fun onMeteredNetwork(): Boolean = context.getSystemService<ConnectivityManager>()?.let {
        it.activeNetwork != null && it.isActiveNetworkMetered
    } ?: false

    /** Downloads (if needed) and installs. [anyNetwork] false waits for Wi-Fi. */
    fun start(app: App, auto: Boolean = false, anyNetwork: Boolean = true) {
        val have = graph.installer.partial(app).length()
        graph.tasks.put(Task(app.packageName, app.release.versionCode, Phase.QUEUED, have, app.release.size, auto = auto))
        DownloadWorker.enqueue(context, app.packageName, auto, anyNetwork)
    }

    /** Stops the download. What is already there stays for a day or so, in case it was a mistake: see [tidy]. */
    fun cancel(packageName: String) {
        DownloadWorker.cancel(context, packageName)
        graph.installer.abandon(packageName)
        graph.tasks.remove(packageName)
        graph.notifier.clear(packageName)
    }

    /** Shows Android's own question again, or starts the installation once more when that question is gone. */
    fun finish(app: App) {
        val question = graph.installer.question(app.packageName)
        if (question != null) context.startActivity(question.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) else start(app)
    }

    fun launchIntent(packageName: String): Intent? = context.packageManager.getLaunchIntentForPackage(packageName)

    fun uninstallIntent(packageName: String): Intent = Intent(Intent.ACTION_DELETE, Uri.fromParts("package", packageName, null))

    /** After a start: removes files and tasks that no longer lead anywhere. */
    fun tidy() {
        val wanted = mutableSetOf<File>()
        for (task in graph.tasks.flow.value.values) {
            val app = graph.catalog.find(task.packageName)
            val installed = graph.phone.query(task.packageName)
            when {
                app == null && graph.catalog.current() == null -> return // nothing known yet, decide later
                app == null || (installed != null && installed.versionCode >= task.versionCode) -> graph.tasks.remove(task.packageName)
                // The question belongs to the process that asked it; from the file it can be asked again.
                task.phase == Phase.CONFIRM && graph.installer.question(task.packageName) == null ->
                    graph.tasks.put(task.copy(phase = Phase.READY))
                task.phase == Phase.INSTALLING && !graph.installer.inProgress(task.packageName) && !DownloadWorker.active(context, task.packageName) ->
                    graph.tasks.put(task.copy(phase = Phase.READY))
                task.phase.running && task.phase != Phase.INSTALLING && !DownloadWorker.active(context, task.packageName) ->
                    graph.tasks.remove(task.packageName)
            }
            if (app != null) wanted += graph.installer.partial(app)
        }
        val old = System.currentTimeMillis() - KEEP_CANCELLED
        graph.installer.directory.listFiles()?.filter { it !in wanted && it.lastModified() < old }?.forEach { it.delete() }
    }

    companion object {
        private const val KEEP_CANCELLED = 24L * 60 * 60 * 1000
        val silentUpdates: Boolean get() = Build.VERSION.SDK_INT >= 31
    }
}
