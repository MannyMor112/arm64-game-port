package io.github.mannymor112.store

import android.graphics.Bitmap
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.test.core.app.ApplicationProvider
import io.github.mannymor112.store.core.*
import io.github.mannymor112.store.ui.*
import org.junit.*
import org.junit.Assert.*
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File

/** Draws the real screens with the real catalog and checks what can be tapped. The pictures land in build/screens. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(application = TestApp::class, sdk = [36], qualifiers = "w411dp-h891dp-xhdpi")
class ScreensTest {
    init {
        if (!runCatching { TestApp.server }.isSuccess) TestApp.server = okhttp3.mockwebserver.MockWebServer().apply { start() }
    }

    @get:Rule val compose = createComposeRule()
    private val calls = mutableListOf<String>()
    private val handler = object : Handler {
        override fun primary(entry: Entry) { calls += "primary ${entry.app.name}" }
        override fun cancel(entry: Entry) { calls += "cancel ${entry.app.name}" }
        override fun uninstall(entry: Entry) { calls += "uninstall ${entry.app.name}" }
        override fun updateAll(entries: List<Entry>) { calls += "all ${entries.size}" }
        override fun refresh() { calls += "refresh" }
        override fun link(url: String) { calls += url }
        override fun settings(values: Settings.Values) { calls += "$values" }
        override fun notificationSettings() { calls += "notifications" }
    }

    private val real: App = System.getProperty("store.catalog").let { path ->
        Assume.assumeTrue("no -PstoreCatalog", path != null)
        val app = CatalogReader().read(File(path!!).readBytes()).games.first()
        // The pictures from the site's folder, where the app would have them after a download.
        val cache = ApplicationProvider.getApplicationContext<TestApp>().cacheDir.resolve("images").apply { mkdirs() }
        File(path).parentFile!!.parentFile!!.resolve("img").listFiles()!!.forEach { it.copyTo(cache.resolve(it.readBytes().sha256()), true) }
        app
    }

    private fun show(name: String, content: @Composable () -> Unit) {
        val images = ApplicationProvider.getApplicationContext<TestApp>().graph.images
        compose.setContent {
            view = androidx.compose.ui.platform.LocalView.current
            StoreTheme { CompositionLocalProvider(LocalImages provides images) { content() } }
        }
        repeat(20) { compose.waitForIdle(); Thread.sleep(50) } // the pictures are decoded on another thread
        shot(name)
    }

    private lateinit var view: android.view.View

    /** Compose's captureToImage waits for a frame that never comes here, so the view draws itself into a bitmap. */
    private fun shot(name: String) = compose.runOnIdle {
        val bitmap = Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888)
        view.draw(android.graphics.Canvas(bitmap))
        val file = File(System.getProperty("store.shots")!!, "$name.png").apply { parentFile!!.mkdirs() }
        file.outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
        assertTrue("$name is empty", (0 until 400).map { bitmap.getPixel(it * 37 % bitmap.width, it * 101 % bitmap.height) }.toSet().size > 1)
    }

    private fun entry(here: Installed? = null, offer: Offer = Offer.Install, app: App = real) = Entry(app, here, offer)
    private fun task(phase: Phase, done: Long = 0, failure: Failure? = null) = Task(real.packageName, real.release.versionCode, phase, done, real.release.size, failure)
    private fun named(name: String, here: Installed?, offer: Offer) = entry(here, offer, real.copy(id = name, packageName = "a.$name", name = name, banner = null))
    private fun home(vararg entries: Entry, problem: CatalogRepository.Problem? = null, store: Entry? = null, loading: Boolean = false): @Composable () -> Unit =
        { HomeScreen(HomeState(entries.toList(), store, loading, problem), handler, { calls += "open ${it.app.name}" }, { calls += "settings" }) }

    @Test @Config(qualifiers = "+night") fun homeFirstVisit() {
        show("home", home(entry()))
        compose.onNodeWithText("Install").performClick()
        compose.onNodeWithContentDescription("Settings").performClick()
        compose.onNodeWithText(real.summary).performClick()
        assertEquals(listOf("primary Alien Arena", "settings", "open Alien Arena"), calls)
    }

    @Test fun homeLight() = show("home-light", home(entry()))

    @Test @Config(qualifiers = "+night") fun homeBusy() {
        show("home-busy", home(entry(null, Offer.Busy(task(Phase.DOWNLOADING, 412_000_000)))))
        compose.onNodeWithText("Cancel").performClick()
        assertEquals(listOf("cancel Alien Arena"), calls)
    }

    /** What the store looks like when the collection has grown. */
    @Test @Config(qualifiers = "+night") fun homeMany() {
        val store = named("Store", installed(1), Offer.Update)
        show(
            "home-many",
            home(
                named("One", null, Offer.Install), named("Two", installed(1), Offer.Update), named("Three", installed(1), Offer.Update),
                named("Four with quite a long name for a game", installed(1), Offer.Retry(task(Phase.FAILED, failure = Failure.SPACE))),
                named("Five", installed(99), Offer.Open), named("Six", null, Offer.Unsupported(Offer.Unsupported.Why.ANDROID)),
                store = store, problem = CatalogRepository.Problem.OFFLINE,
            ),
        )
        compose.onNodeWithText("Update all").performScrollTo().performClick()
        assertEquals(listOf("all 2"), calls)
        compose.onNode(hasSetTextAction()).performTextInput("six")
        compose.onNodeWithText("Needs Android 10 or newer").assertExists()
        compose.onNodeWithText("Two").assertDoesNotExist()
    }

    @Test fun homeEmpty() {
        show("home-empty", home(problem = CatalogRepository.Problem.OFFLINE))
        compose.onNodeWithText("Try again").performClick()
        assertEquals(listOf("refresh"), calls)
    }

    @Test @Config(qualifiers = "w411dp-h2300dp-night-xhdpi") fun detail() {
        show("detail") { DetailScreen(entry(installed(1), Offer.Update), handler) { calls += "back" } }
        compose.onNodeWithText("Uninstall").performClick()
        assertTrue("asks first", calls.isEmpty())
        compose.onAllNodesWithText("Uninstall").onLast().performClick()
        compose.onNodeWithText("Source code").performClick()
        assertEquals(listOf("uninstall Alien Arena", real.sourceUrl), calls)
        compose.onAllNodesWithContentDescription(real.screenshots[0].description).onFirst().performClick()
        compose.onNodeWithContentDescription("Close").assertExists()
    }

    @Test @Config(qualifiers = "w891dp-h411dp-night-xhdpi") fun landscape() = show("home-landscape", home(entry(), named("Second", null, Offer.Install)))

    @Test @Config(qualifiers = "w320dp-h640dp-xhdpi", fontScale = 1.5f) fun smallPhoneLargeText() =
        show("home-small", home(entry(null, Offer.Finish(task(Phase.CONFIRM)))))

    @Test fun settings() {
        show("settings") { SettingsScreen(Settings.Values(true, true, true), true, false, 0, handler) {} }
        compose.onNodeWithText("Update games automatically").performClick()
        assertEquals(listOf("${Settings.Values(false, true, true)}"), calls)
        assertTrue(compose.onAllNodes(SemanticsMatcher.keyIsDefined(SemanticsActions.OnClick)).fetchSemanticsNodes().size >= 5)
    }
}
