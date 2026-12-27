package io.github.mannymor112.store

import android.Manifest
import android.content.ActivityNotFoundException
import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.provider.Settings as AndroidSettings
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.res.stringResource
import androidx.core.net.toUri
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.lifecycleScope
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.Offer
import io.github.mannymor112.store.core.offer
import io.github.mannymor112.store.ui.DetailScreen
import io.github.mannymor112.store.ui.Entry
import io.github.mannymor112.store.ui.Handler
import io.github.mannymor112.store.ui.HomeScreen
import io.github.mannymor112.store.ui.HomeState
import io.github.mannymor112.store.ui.LocalImages
import io.github.mannymor112.store.ui.SettingsScreen
import io.github.mannymor112.store.ui.StoreTheme
import io.github.mannymor112.store.ui.size
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity(), Handler {
    private var openPackage by mutableStateOf<String?>(null)
    private var openSettings by mutableStateOf(false)
    private var askPermission by mutableStateOf(false)
    private var askMobile by mutableStateOf(false)
    private var notificationsAllowed by mutableStateOf(true)
    private var lastCheck by mutableStateOf(0L)

    /** What waits for the answer to one of the two questions above, by package name so that it survives a restart. */
    private var pending = arrayListOf<String>()

    private val notificationPermission = registerForActivityResult(ActivityResultContracts.RequestPermission()) { notificationsAllowed = it }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        if (savedInstanceState == null) {
            openPackage = intent.getStringExtra(OPEN)
        } else {
            openPackage = savedInstanceState.getString(OPEN)
            openSettings = savedInstanceState.getBoolean("settings")
            pending = savedInstanceState.getStringArrayList("pending") ?: arrayListOf()
            askPermission = savedInstanceState.getBoolean("askPermission")
            askMobile = savedInstanceState.getBoolean("askMobile")
        }
        setContent { StoreTheme { CompositionLocalProvider(LocalImages provides graph.images) { Screens() } } }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(OPEN, openPackage)
        outState.putBoolean("settings", openSettings)
        outState.putStringArrayList("pending", pending)
        outState.putBoolean("askPermission", askPermission)
        outState.putBoolean("askMobile", askMobile)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        openSettings = false
        openPackage = intent.getStringExtra(OPEN)
    }

    override fun onResume() {
        super.onResume()
        notificationsAllowed = graph.notifier.allowed()
        lastCheck = graph.settings.lastCheck
        graph.scope.launch { graph.phone.refresh(graph.catalog.current()) }
        if (System.currentTimeMillis() - lastCheck > REFRESH_AFTER) refresh()
        // Back from Android's settings with the permission: go on without another tap.
        if (askPermission && graph.actions.canInstall()) {
            askPermission = false
            proceed()
        }
    }

    @Composable
    private fun Screens() {
        val catalog by graph.catalog.flow.collectAsStateWithLifecycle()
        val installed by graph.phone.installed.collectAsStateWithLifecycle()
        val tasks by graph.tasks.flow.collectAsStateWithLifecycle()
        val settings by graph.settings.values.collectAsStateWithLifecycle()
        fun entry(app: App): Entry {
            val here = installed[app.packageName]
            return Entry(app, here, offer(app, here, tasks[app.packageName], graph.phone.device, BuildConfig.VERSION_CODE))
        }
        val state = HomeState(catalog.catalog?.games.orEmpty().map(::entry), catalog.catalog?.store?.let(::entry), catalog.loading, catalog.problem)
        val grid = rememberLazyGridState() // kept here, so that "Back" returns to the same place
        val shown = state.entries.find { it.app.packageName == openPackage }

        BackHandler(openSettings || shown != null) { if (openSettings) openSettings = false else openPackage = null }
        when {
            openSettings -> SettingsScreen(settings, Actions.silentUpdates, notificationsAllowed, lastCheck, this) { openSettings = false }
            shown != null -> DetailScreen(shown, this) { openPackage = null }
            else -> HomeScreen(state, this, { openPackage = it.app.packageName }, { openSettings = true }, grid)
        }
        if (askPermission) {
            Question(R.string.permission_title, stringResource(R.string.permission_text), R.string.permission_go, R.string.cancel, {
                open(graph.actions.installPermissionScreen()) // the answer is read in onResume
            }, { askPermission = false; pending.clear() }, { askPermission = false; pending.clear() })
        }
        if (askMobile) {
            val total = (state.entries + listOfNotNull(state.store)).filter { it.app.packageName in pending }.sumOf { it.app.release.size }
            Question(R.string.mobile_title, stringResource(R.string.mobile_text, size(total)), R.string.mobile_now, R.string.mobile_wait, {
                askMobile = false
                begin(anyNetwork = true)
            }, { askMobile = false; begin(anyNetwork = false) }, { askMobile = false; pending.clear() })
        }
    }

    @Composable
    private fun Question(title: Int, text: String, yes: Int, no: Int, onYes: () -> Unit, onNo: () -> Unit, onDismiss: () -> Unit) = AlertDialog(
        onDismiss, title = { Text(stringResource(title)) }, text = { Text(text) },
        confirmButton = { TextButton(onYes) { Text(stringResource(yes)) } },
        dismissButton = { TextButton(onNo) { Text(stringResource(no)) } },
    )

    // --- Handler ---

    override fun primary(entry: Entry) {
        when (entry.offer) {
            Offer.Open -> graph.actions.launchIntent(entry.app.packageName)?.let(::open)
            is Offer.Finish -> if (graph.actions.canInstall()) graph.actions.finish(entry.app) else request(listOf(entry))
            Offer.Install, Offer.Update, is Offer.Retry -> request(listOf(entry))
            is Offer.Busy, is Offer.Unsupported, Offer.OtherSigner -> Unit
        }
    }

    override fun updateAll(entries: List<Entry>) = request(entries)

    private fun request(entries: List<Entry>) {
        pending = ArrayList(entries.map { it.app.packageName })
        if (graph.actions.canInstall()) proceed() else askPermission = true
    }

    private fun proceed() {
        val apps = pending.mapNotNull(graph.catalog::find)
        val rest = apps.sumOf { (it.release.size - graph.installer.partial(it).length()).coerceAtLeast(0) }
        if (rest > MOBILE_LIMIT && graph.actions.onMeteredNetwork()) askMobile = true else begin(anyNetwork = true)
    }

    private fun begin(anyNetwork: Boolean) {
        pending.mapNotNull(graph.catalog::find).forEach { graph.actions.start(it, anyNetwork = anyNetwork) }
        pending.clear()
        // Asked once, at the moment it is useful: the download goes on while the user does something else.
        if (Build.VERSION.SDK_INT >= 33 && !graph.notifier.allowed() && !graph.settings.askedForNotifications) {
            graph.settings.askedForNotifications = true
            notificationPermission.launch(Manifest.permission.POST_NOTIFICATIONS)
        }
    }

    override fun cancel(entry: Entry) = graph.actions.cancel(entry.app.packageName)

    override fun uninstall(entry: Entry) = open(graph.actions.uninstallIntent(entry.app.packageName))

    override fun refresh() {
        lifecycleScope.launch {
            if (graph.catalog.refresh()) {
                lastCheck = System.currentTimeMillis()
                graph.settings.lastCheck = lastCheck
                graph.phone.refresh(graph.catalog.current())
                // Seen on the screen, so no notification later.
                graph.settings.knownGames = graph.settings.knownGames.orEmpty() + graph.catalog.current()?.games.orEmpty().map { it.id }
            }
        }
    }

    override fun link(url: String) {
        if (url.startsWith("https://")) open(Intent(Intent.ACTION_VIEW, url.toUri()))
    }

    override fun settings(values: Settings.Values) = graph.settings.set(values)

    override fun notificationSettings() =
        open(Intent(AndroidSettings.ACTION_APP_NOTIFICATION_SETTINGS).putExtra(AndroidSettings.EXTRA_APP_PACKAGE, packageName))

    private fun open(intent: Intent) {
        try {
            startActivity(intent)
        } catch (e: ActivityNotFoundException) {
            android.util.Log.w(TAG, "nothing opens $intent", e)
        }
    }

    companion object {
        const val OPEN = "open"
        private const val REFRESH_AFTER = 15L * 60 * 1000
        private const val MOBILE_LIMIT = 50L * 1024 * 1024
    }
}
