package io.github.mannymor112.store

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.app.NotificationChannelCompat
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.ContextCompat
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.Phase

class Notifier(private val context: Context) {
    private val manager = NotificationManagerCompat.from(context)

    fun createChannels() {
        fun channel(id: String, importance: Int, name: Int, about: Int) =
            NotificationChannelCompat.Builder(id, importance).setName(context.getString(name)).setDescription(context.getString(about)).build()
        manager.createNotificationChannelsCompat(
            listOf(
                channel(PROGRESS, NotificationManagerCompat.IMPORTANCE_LOW, R.string.channel_progress, R.string.channel_progress_about),
                channel(UPDATES, NotificationManagerCompat.IMPORTANCE_DEFAULT, R.string.channel_updates, R.string.channel_updates_about),
                channel(NEW, NotificationManagerCompat.IMPORTANCE_LOW, R.string.channel_new, R.string.channel_new_about),
            ),
        )
    }

    fun allowed(): Boolean = Build.VERSION.SDK_INT < 33 ||
        ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED

    private fun open(packageName: String?): PendingIntent = PendingIntent.getActivity(
        context, packageName.hashCode(),
        Intent(context, MainActivity::class.java).putExtra(MainActivity.OPEN, packageName).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP),
        PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
    )

    private fun builder(channel: String) = NotificationCompat.Builder(context, channel)
        .setSmallIcon(R.drawable.ic_notification).setColor(context.getColor(R.color.brand)).setAutoCancel(true)

    fun progress(app: App, phase: Phase, done: Long, total: Long): Notification = builder(PROGRESS)
        .setContentTitle(app.name)
        .setContentText(
            context.getString(
                when (phase) {
                    Phase.VERIFYING -> R.string.phase_verifying
                    Phase.INSTALLING -> R.string.phase_installing
                    Phase.QUEUED -> R.string.phase_queued
                    else -> R.string.phase_downloading
                },
            ),
        )
        .setProgress(1000, if (total > 0) (done * 1000 / total).toInt() else 0, total <= 0)
        .setOngoing(true).setOnlyAlertOnce(true).setAutoCancel(false)
        .setContentIntent(open(app.packageName))
        .build()

    fun showProgress(app: App, phase: Phase, done: Long, total: Long) = post(PROGRESS_ID, progress(app, phase, done, total))

    fun confirm(packageName: String, name: String, question: Intent) = post(
        id(packageName),
        builder(UPDATES).setContentTitle(name).setContentText(context.getString(R.string.notify_confirm))
            .setContentIntent(
                PendingIntent.getActivity(context, id(packageName), question, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE),
            ).build(),
    )

    fun installed(packageName: String, name: String) = post(
        id(packageName),
        builder(UPDATES).setSilent(true).setContentTitle(name).setContentText(context.getString(R.string.notify_installed)).setContentIntent(open(packageName)).build(),
    )

    fun failed(packageName: String, name: String) = post(
        id(packageName),
        builder(UPDATES).setContentTitle(name).setContentText(context.getString(R.string.notify_failed)).setContentIntent(open(packageName)).build(),
    )

    fun updates(apps: List<App>) = post(
        UPDATES_ID,
        builder(UPDATES)
            .setContentTitle(context.resources.getQuantityString(R.plurals.notify_updates, apps.size, apps.size))
            .setContentText(apps.joinToString { it.name })
            .setContentIntent(open(apps.singleOrNull()?.packageName)).build(),
    )

    fun newGames(apps: List<App>) = post(
        NEW_ID,
        builder(NEW)
            .setContentTitle(context.resources.getQuantityString(R.plurals.notify_new, apps.size, apps.size))
            .setContentText(apps.joinToString { it.name })
            .setContentIntent(open(apps.singleOrNull()?.packageName)).build(),
    )

    fun clear(packageName: String) = manager.cancel(id(packageName))

    private fun id(packageName: String) = packageName.hashCode() or 0x100 // never one of the small fixed IDs

    @SuppressLint("MissingPermission") // checked by allowed()
    private fun post(id: Int, notification: Notification) {
        if (allowed()) manager.notify(id, notification)
    }

    companion object {
        const val PROGRESS = "progress"
        const val UPDATES = "updates"
        const val NEW = "new"
        const val PROGRESS_ID = 1
        const val UPDATES_ID = 2
        const val NEW_ID = 3
    }
}
