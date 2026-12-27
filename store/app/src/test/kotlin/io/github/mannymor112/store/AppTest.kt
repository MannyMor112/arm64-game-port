package io.github.mannymor112.store

import android.app.Application
import android.content.Intent
import android.content.pm.PackageInfo
import android.content.pm.PackageInstaller
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.lifecycle.Lifecycle
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import androidx.work.ListenableWorker
import androidx.work.testing.TestListenableWorkerBuilder
import androidx.work.testing.WorkManagerTestInitHelper
import androidx.work.workDataOf
import io.github.mannymor112.store.core.*
import io.github.mannymor112.store.install.InstallReceiver
import io.github.mannymor112.store.work.CheckWorker
import io.github.mannymor112.store.work.DownloadWorker
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.*
import okio.Buffer
import org.junit.*
import org.junit.Assert.*
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.security.KeyPairGenerator
import java.security.Signature
import java.security.spec.ECGenParameterSpec
import java.util.Base64

/** Test server and keys in place of the real ones; everything else is the app as it is. */
class TestApp : StoreApp() {
    override fun createGraph(): Graph {
        WorkManagerTestInitHelper.initializeTestWorkManager(this)
        val http = OkHttpClient.Builder().addInterceptor { chain ->
            val url = server.url(chain.request().url.encodedPath)
            chain.proceed(chain.request().newBuilder().url(url).build())
        }.build()
        val keys = mapOf("primary" to Base64.getEncoder().encodeToString(pair.public.encoded))
        return Graph(this, CatalogReader(keys), listOf("https://one.example/catalog", "https://two.example/catalog2"), Downloader(http, {}))
    }

    companion object {
        lateinit var server: MockWebServer
        val pair = KeyPairGenerator.getInstance("EC").apply { initialize(ECGenParameterSpec("secp256r1")) }.generateKeyPair()!!
    }
}

@RunWith(RobolectricTestRunner::class)
@Config(application = TestApp::class, sdk = [36], qualifiers = "w411dp-h891dp")
class AppTest {
    private val files = java.util.concurrent.ConcurrentHashMap<String, ByteArray>()
    private val apk = ByteArray(200_000) { (it * 7).toByte() }
    private val graph get() = ApplicationProvider.getApplicationContext<TestApp>().graph
    private val app get() = ApplicationProvider.getApplicationContext<Application>()
    private val pkg = "org.example.game"

    @get:Rule val compose = createEmptyComposeRule()

    /** The real activity: loads the catalog, asks for the permission once, goes on by itself when it is there. */
    @Test fun theActivityInstallsAfterThePermission() {
        val g = real(); publish(1, g)
        shadowOf(app.packageManager).setCanRequestPackageInstalls(false)
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            compose.waitUntil(15_000) { compose.onAllNodesWithText("Install").fetchSemanticsNodes().isNotEmpty() }
            compose.onNodeWithText("Install").performClick()
            compose.onNodeWithText("Allow the store to install games").assertExists()
            assertNull("nothing starts before the permission", graph.tasks[pkg])
            scenario.recreate() // turned while the question is open
            compose.onNodeWithText("Open settings").performClick()
            assertEquals(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, shadowOf(app).nextStartedActivity.action)
            scenario.moveToState(Lifecycle.State.STARTED)
            shadowOf(app.packageManager).setCanRequestPackageInstalls(true)
            scenario.moveToState(Lifecycle.State.RESUMED)
            compose.waitForIdle()
            assertNotNull("goes on without another tap", graph.tasks[pkg])
            compose.onNodeWithText("Allow the store to install games").assertDoesNotExist()
        }
    }

    @Before fun start() {
        TestApp.server = MockWebServer().apply {
            dispatcher = object : Dispatcher() {
                override fun dispatch(request: RecordedRequest) =
                    files[request.path]?.let { MockResponse().setBody(Buffer().write(it)) } ?: MockResponse().setResponseCode(404)
            }
            start()
        }
    }

    @After fun stop() = TestApp.server.shutdown()

    private fun publish(sequence: Long, vararg games: App, store: App? = null, path: String = "/catalog") {
        val payload = Json.encodeToString(Catalog(1, sequence, store = store, games = games.toList())).toByteArray()
        val sig = Signature.getInstance("SHA256withECDSA").run { initSign(TestApp.pair.private); update(CatalogReader.CONTEXT); update(payload); sign() }
        val b64 = Base64.getEncoder()
        files[path] = Json.encodeToString(Envelope(b64.encodeToString(payload), listOf(Envelope.Sig("primary", b64.encodeToString(sig))))).toByteArray()
    }

    private fun real(version: Long = 2, sha: String = apk.sha256()) =
        game(pkg, version, sha = sha, url = "https://files.example/game.apk", size = apk.size.toLong())
            .let { it.copy(release = it.release.copy(abis = emptyList())) } // the test phone is an old one
            .also { files["/game.apk"] = apk }

    private fun archive(app: App, name: String = app.packageName, version: Long = app.release.versionCode) = shadowOf(this.app.packageManager)
        .setPackageArchiveInfo(graph.installer.partial(app).path, PackageInfo().apply { packageName = name; longVersionCode = version })

    private fun work(auto: Boolean = false): ListenableWorker.Result = runBlocking {
        TestListenableWorkerBuilder<DownloadWorker>(app).setInputData(workDataOf("package" to pkg, "auto" to auto)).build().doWork()
    }

    private fun begin(app: App) = graph.tasks.put(Task(app.packageName, app.release.versionCode, Phase.QUEUED))

    private fun result(status: Int, version: Long = 2, session: Int = -1, more: Intent.() -> Unit = {}) = graph.installer.onResult(
        Intent().putExtra(InstallReceiver.PACKAGE, pkg).putExtra(InstallReceiver.VERSION, version).putExtra(InstallReceiver.SESSION, session)
            .putExtra(PackageInstaller.EXTRA_STATUS, status).apply(more),
    )

    @Test fun downloadsChecksAndHandsOver() = runBlocking {
        val g = real(); publish(1, g)
        assertTrue(graph.catalog.refresh())
        archive(g); begin(g)
        assertEquals(ListenableWorker.Result.success(), work())
        assertEquals(Phase.INSTALLING, graph.tasks[pkg]?.phase)
        val session = app.packageManager.packageInstaller.mySessions.single()
        assertEquals(pkg, session.appPackageName)
        assertTrue("kept until Android says yes", graph.installer.partial(g).exists())

        result(PackageInstaller.STATUS_PENDING_USER_ACTION) { putExtra(Intent.EXTRA_INTENT, Intent("ask")) }
        assertEquals(Phase.CONFIRM, graph.tasks[pkg]?.phase)
        result(PackageInstaller.STATUS_FAILURE_ABORTED)
        assertEquals("the user said no: the file waits", Phase.READY, graph.tasks[pkg]?.phase)
        result(PackageInstaller.STATUS_SUCCESS)
        assertNull(graph.tasks[pkg])
        assertFalse(graph.installer.partial(g).exists())
    }

    @Test fun refusesAFileThatIsNotTheOneInTheCatalog() = runBlocking {
        val g = real(sha = "f".repeat(64)); publish(1, g); graph.catalog.refresh(); archive(g); begin(g)
        assertEquals(ListenableWorker.Result.failure(), work())
        assertEquals(Failure.CORRUPT, graph.tasks[pkg]?.failure)
        assertFalse(graph.installer.partial(g).exists())
        assertTrue(app.packageManager.packageInstaller.mySessions.isEmpty())
    }

    @Test fun refusesAnotherApp() = runBlocking {
        val g = real(); publish(1, g); graph.catalog.refresh(); begin(g)
        archive(g, name = "org.evil")
        work()
        assertEquals(Failure.WRONG_APP, graph.tasks[pkg]?.failure)
        begin(g); archive(g, version = 1)
        work()
        assertEquals(Failure.WRONG_APP, graph.tasks[pkg]?.failure)
    }

    @Test fun aCancelledTaskStaysCancelled() = runBlocking {
        val g = real(); publish(1, g); graph.catalog.refresh(); archive(g)
        assertEquals(ListenableWorker.Result.failure(), work())
        assertNull(graph.tasks[pkg])
        begin(g); work()
        val session = app.packageManager.packageInstaller.mySessions.single().sessionId
        graph.actions.cancel(pkg)
        result(PackageInstaller.STATUS_FAILURE_ABORTED, session = session)
        assertNull("the late answer of the dropped session", graph.tasks[pkg])
    }

    @Test fun aMissingFileIsExplained() = runBlocking {
        val g = real(); publish(1, g); graph.catalog.refresh(); files.remove("/game.apk"); begin(g)
        work()
        assertEquals(Failure.GONE, graph.tasks[pkg]?.failure)
    }

    @Test fun catalogFallsBackAndSurvivesARestart() = runBlocking {
        publish(3, real(), path = "/catalog2")
        assertTrue("second address", graph.catalog.refresh())
        publish(2, path = "/catalog"); files.remove("/catalog2")
        assertFalse("an older catalog is refused", graph.catalog.refresh())
        assertEquals(3L, graph.catalog.current()?.sequence)
        val again = Graph(app, CatalogReader(mapOf("primary" to Base64.getEncoder().encodeToString(TestApp.pair.public.encoded))), emptyList())
        again.catalog.load()
        assertEquals(1, again.catalog.current()?.games?.size)
        begin(real())
        assertEquals("tasks too", Phase.QUEUED, Tasks(app)[pkg]?.phase)
    }

    @Test fun aForgedCatalogChangesNothing() = runBlocking {
        publish(1, real()); graph.catalog.refresh()
        files["/catalog"] = files["/catalog"]!!.decodeToString().replace("\"key\":\"primary\"", "\"key\":\"other\"").toByteArray()
        assertFalse(graph.catalog.refresh())
        assertEquals(CatalogRepository.Problem.UNTRUSTED, graph.catalog.flow.value.problem)
        assertEquals(1, graph.catalog.current()?.games?.size)
    }

    @Test fun theBackgroundCheckTellsOnceAboutUpdatesAndNewGames() = runBlocking {
        fun check() = runBlocking { TestListenableWorkerBuilder<CheckWorker>(app).build().doWork() }
        val notes = shadowOf(app.getSystemService(android.app.NotificationManager::class.java))
        shadowOf(app).grantPermissions(android.Manifest.permission.POST_NOTIFICATIONS)
        shadowOf(app.packageManager).installPackage(PackageInfo().apply { packageName = pkg; longVersionCode = 1; versionName = "1" })
        publish(1, real()); check()
        assertEquals("an update; the first catalog has no new games", 1, notes.size())
        assertNotNull(notes.getNotification(Notifier.UPDATES_ID))
        app.getSystemService(android.app.NotificationManager::class.java).cancelAll()
        check()
        assertEquals("not twice", 0, notes.size())
        publish(2, real(), game("org.example.second", name = "Second")); check()
        assertNotNull(notes.getNotification(Notifier.NEW_ID))
        assertNull(notes.getNotification(Notifier.UPDATES_ID))
    }

    @Test fun picturesMustMatchTheirHash() = runBlocking {
        files["/i"] = byteArrayOf(1, 2, 3)
        assertNull(graph.images.load(Asset("https://x/i", "0".repeat(64), 3), 100))
        assertTrue(app.cacheDir.resolve("images").listFiles().isNullOrEmpty())
    }
}
