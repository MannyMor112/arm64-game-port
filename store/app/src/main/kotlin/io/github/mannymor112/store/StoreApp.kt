package io.github.mannymor112.store

import android.app.Activity
import android.app.Application
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Bundle
import androidx.core.content.ContextCompat
import io.github.mannymor112.store.core.CatalogReader
import io.github.mannymor112.store.core.Config
import io.github.mannymor112.store.core.Downloader
import io.github.mannymor112.store.install.Installer
import io.github.mannymor112.store.work.CheckWorker
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

/** The few long-lived objects of the app, wired by hand. */
class Graph(
    val app: Application,
    reader: CatalogReader = CatalogReader(),
    urls: List<String> = Config.CATALOG_URLS,
    val downloader: Downloader = Downloader(Downloader.client()),
) {
    val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    val settings = Settings(app)
    val catalog = CatalogRepository(app, reader, downloader, urls)
    val phone = Phone(app)
    val tasks = Tasks(app)
    val images = Images(app, downloader)
    val notifier = Notifier(app)
    val installer = Installer(this)
    val actions = Actions(this)

    /** True while one of the store's screens is visible. */
    @Volatile var visible = false
}

open class StoreApp : Application() {
    lateinit var graph: Graph

    protected open fun createGraph() = Graph(this)

    override fun onCreate() {
        super.onCreate()
        graph = createGraph()
        graph.notifier.createChannels()
        registerActivityLifecycleCallbacks(object : ActivityLifecycleCallbacks {
            private var started = 0
            override fun onActivityStarted(activity: Activity) { started++; graph.visible = true }
            override fun onActivityStopped(activity: Activity) { started--; graph.visible = started > 0 }
            override fun onActivityCreated(activity: Activity, state: Bundle?) = Unit
            override fun onActivityResumed(activity: Activity) = Unit
            override fun onActivityPaused(activity: Activity) = Unit
            override fun onActivitySaveInstanceState(activity: Activity, state: Bundle) = Unit
            override fun onActivityDestroyed(activity: Activity) = Unit
        })
        val changes = IntentFilter().apply {
            addAction(Intent.ACTION_PACKAGE_ADDED)
            addAction(Intent.ACTION_PACKAGE_REMOVED)
            addAction(Intent.ACTION_PACKAGE_REPLACED)
            addDataScheme("package")
        }
        ContextCompat.registerReceiver(this, object : BroadcastReceiver() {
            override fun onReceive(context: Context, intent: Intent) {
                graph.scope.launch { graph.phone.refresh(graph.catalog.current()) }
            }
        }, changes, ContextCompat.RECEIVER_NOT_EXPORTED) // the system may still send to it
        graph.scope.launch {
            graph.catalog.load()
            graph.phone.refresh(graph.catalog.current())
            graph.actions.tidy()
        }
        CheckWorker.schedule(this)
    }
}

val Context.graph: Graph get() = (applicationContext as StoreApp).graph
