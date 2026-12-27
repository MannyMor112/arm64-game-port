package io.github.mannymor112.store.core

import kotlinx.serialization.Serializable

/** What the phone is, as far as a release cares. */
data class Device(val sdk: Int, val abis: List<String>)

data class Installed(
    val versionCode: Long,
    val versionName: String,
    val signers: Set<String>,
    /** This store installed it, so Android lets the store update it without asking. */
    val byUs: Boolean,
)

@Serializable
enum class Phase { QUEUED, DOWNLOADING, VERIFYING, INSTALLING, READY, CONFIRM, FAILED }

@Serializable
enum class Failure { NETWORK, SERVER, SPACE, CORRUPT, WRONG_APP, CONFLICT, INCOMPATIBLE, BLOCKED, INVALID, GONE, OTHER }

/** One download or installation that is under way, waits for the user, or failed. */
@Serializable
data class Task(
    val packageName: String,
    val versionCode: Long,
    val phase: Phase,
    val done: Long = 0,
    val total: Long = 0,
    val failure: Failure? = null,
    /** Started by the background check, not by a tap. */
    val auto: Boolean = false,
)

/** What the main button of a game offers. */
sealed interface Offer {
    data object Install : Offer
    data object Update : Offer
    data object Open : Offer
    data class Busy(val task: Task) : Offer
    /** Downloaded and checked; one tap (and Android's question) finishes it. */
    data class Finish(val task: Task) : Offer
    data class Retry(val task: Task) : Offer
    data class Unsupported(val why: Why) : Offer {
        enum class Why { ANDROID, CPU, STORE }
    }
    /** Installed from elsewhere with another key: Android refuses the update until the old copy is removed. */
    data object OtherSigner : Offer
}

fun unsupported(app: App, device: Device, storeVersion: Int): Offer.Unsupported.Why? = when {
    app.minStoreVersion > storeVersion -> Offer.Unsupported.Why.STORE
    app.release.minSdk > device.sdk -> Offer.Unsupported.Why.ANDROID
    app.release.abis.isNotEmpty() && app.release.abis.none(device.abis::contains) -> Offer.Unsupported.Why.CPU
    else -> null
}

fun hasUpdate(app: App, installed: Installed?): Boolean =
    installed != null && installed.versionCode < app.release.versionCode

fun signerFits(app: App, installed: Installed?): Boolean =
    installed == null || installed.signers.isEmpty() || installed.signers.any(app.signers::contains)

fun offer(app: App, installed: Installed?, task: Task?, device: Device, storeVersion: Int): Offer {
    // A task for a release that is meanwhile installed or replaced says nothing any more, unless it is still running.
    val current = task?.takeIf {
        it.versionCode > (installed?.versionCode ?: 0) &&
            (it.versionCode == app.release.versionCode || it.phase !in setOf(Phase.READY, Phase.CONFIRM, Phase.FAILED))
    }
    if (current != null) {
        return when (current.phase) {
            Phase.READY, Phase.CONFIRM -> Offer.Finish(current)
            Phase.FAILED -> Offer.Retry(current)
            else -> Offer.Busy(current)
        }
    }
    val why = unsupported(app, device, storeVersion)
    return when {
        installed != null && !hasUpdate(app, installed) -> Offer.Open
        why != null -> if (installed != null && why != Offer.Unsupported.Why.STORE) Offer.Open else Offer.Unsupported(why)
        !signerFits(app, installed) -> Offer.OtherSigner
        installed != null -> Offer.Update
        else -> Offer.Install
    }
}

/** Free space needed to finish: the rest of the download, Android's own copy of the APK, then what the game unpacks. */
fun spaceNeeded(release: Release, alreadyDownloaded: Long, firstInstall: Boolean): Long {
    val rest = (release.size - alreadyDownloaded).coerceAtLeast(0)
    val whileInstalling = rest + release.size
    val afterwards = if (firstInstall) rest + release.extraBytes else 0 // the download is deleted by then
    return maxOf(whileInstalling, afterwards) + SPARE
}

const val SPARE = 200L * 1024 * 1024

private val PERMANENT = setOf(Failure.CORRUPT, Failure.WRONG_APP, Failure.INVALID, Failure.INCOMPATIBLE, Failure.CONFLICT, Failure.BLOCKED, Failure.GONE)

enum class AutoAction { INSTALL, NOTIFY, NOTHING }

/** What the background check does with one app. */
fun autoAction(app: App, installed: Installed?, task: Task?, device: Device, storeVersion: Int, enabled: Boolean): AutoAction {
    if (installed == null || !hasUpdate(app, installed)) return AutoAction.NOTHING
    return when (offer(app, installed, task, device, storeVersion)) {
        is Offer.Update, is Offer.Retry ->
            // The same file would fail the same way. A new release starts afresh.
            if (task?.versionCode == app.release.versionCode && task.failure in PERMANENT) AutoAction.NOTHING
            // Without "installed by us" Android would put a question on the screen out of nowhere.
            else if (enabled && installed.byUs && device.sdk >= 31) AutoAction.INSTALL else AutoAction.NOTIFY
        is Offer.Finish -> if (enabled && installed.byUs && device.sdk >= 31 && task?.phase == Phase.READY) AutoAction.INSTALL else AutoAction.NOTIFY
        else -> AutoAction.NOTHING
    }
}
