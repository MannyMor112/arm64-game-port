package io.github.mannymor112.store

import io.github.mannymor112.store.core.*
import io.github.mannymor112.store.ui.Entry
import io.github.mannymor112.store.ui.sections
import org.junit.Assert.*
import org.junit.Test

class StateTest {
    private val phone = Device(36, listOf("arm64-v8a"))
    private fun offer(app: App = game(), here: Installed? = null, task: Task? = null, device: Device = phone, store: Int = 1): Offer = offer(app = app, installed = here, task = task, device = device, storeVersion = store)
    private fun task(phase: Phase, version: Long = 2, failure: Failure? = null) = Task("org.example.game", version, phase, failure = failure)

    @Test fun theNormalLife() {
        assertEquals(Offer.Install, offer())
        assertTrue(offer(task = task(Phase.DOWNLOADING)) is Offer.Busy)
        assertTrue(offer(task = task(Phase.READY)) is Offer.Finish)
        assertTrue(offer(task = task(Phase.CONFIRM)) is Offer.Finish)
        assertEquals(Offer.Open, offer(here = installed(2)))
        assertEquals(Offer.Update, offer(here = installed(1)))
        assertEquals("a newer copy from elsewhere stays", Offer.Open, offer(here = installed(9)))
    }

    @Test fun oldTasksAreForgotten() {
        assertEquals("installed meanwhile", Offer.Open, offer(here = installed(2), task = task(Phase.INSTALLING)))
        assertEquals("a newer release came", Offer.Update, offer(game(version = 3), installed(1), task(Phase.FAILED)))
        assertEquals(Offer.Install, offer(game(version = 3), null, task(Phase.READY)))
        assertTrue("still running", offer(game(version = 3), null, task(Phase.DOWNLOADING)) is Offer.Busy)
    }

    @Test fun explainsWhatCannotWork() {
        assertEquals(Offer.Unsupported(Offer.Unsupported.Why.ANDROID), offer(game(minSdk = 37)))
        assertEquals(Offer.Unsupported(Offer.Unsupported.Why.CPU), offer(device = Device(36, listOf("x86_64"))))
        assertEquals(Offer.Unsupported(Offer.Unsupported.Why.STORE), offer(game().copy(minStoreVersion = 2)))
        assertEquals("the old version still opens", Offer.Open, offer(game(minSdk = 37), installed(1)))
        assertEquals(Offer.OtherSigner, offer(here = installed(1, OTHER_CERT)))
        assertEquals("no update, no complaint", Offer.Open, offer(here = installed(2, OTHER_CERT)))
    }

    @Test fun space() {
        val mb = 1024L * 1024
        val r = game(size = 900 * mb).release
        assertEquals(1800 * mb + SPARE, spaceNeeded(r, 0, true))
        assertEquals(900 * mb + SPARE, spaceNeeded(r, 900 * mb, true))
        assertEquals("unpacked data counts for a first install", 2900 * mb + SPARE, spaceNeeded(r.copy(extraBytes = 2000 * mb), 0, true))
        assertEquals("but not for an update", 1800 * mb + SPARE, spaceNeeded(r.copy(extraBytes = 2000 * mb), 0, false))
    }

    @Test fun background() {
        fun auto(here: Installed? = installed(1), task: Task? = null, device: Device = phone, on: Boolean = true, app: App = game()) = autoAction(app, here, task, device, 1, on)
        assertEquals(AutoAction.INSTALL, auto())
        assertEquals("nothing is installed unasked", AutoAction.NOTHING, auto(here = null))
        assertEquals(AutoAction.NOTHING, auto(here = installed(2)))
        assertEquals(AutoAction.NOTIFY, auto(on = false))
        assertEquals("Android would ask", AutoAction.NOTIFY, auto(here = installed(1, byUs = false)))
        assertEquals(AutoAction.NOTIFY, auto(device = Device(30, phone.abis)))
        assertEquals(AutoAction.NOTHING, auto(here = installed(1, OTHER_CERT)))
        assertEquals(AutoAction.NOTHING, auto(task = task(Phase.DOWNLOADING)))
        assertEquals(AutoAction.INSTALL, auto(task = task(Phase.READY)))
        assertEquals(AutoAction.NOTIFY, auto(task = task(Phase.CONFIRM)))
        assertEquals(AutoAction.INSTALL, auto(task = task(Phase.FAILED, failure = Failure.NETWORK)))
        assertEquals("no 900 MB twice a day for a broken file", AutoAction.NOTHING, auto(task = task(Phase.FAILED, failure = Failure.CORRUPT)))
        assertEquals("a new release gets a new chance", AutoAction.INSTALL, auto(task = task(Phase.FAILED, failure = Failure.CORRUPT), app = game(version = 3)))
    }

    @Test fun listOrderAndSearch() {
        fun e(name: String, here: Installed?) = Entry(game(pkg = "a.$name", name = name), here, Offer.Install)
        val all = listOf(e("Doom", null), e("Tycoon", installed(1)), e("Arena", installed(2)))
        val (updates, here, others) = sections(all, "")
        assertEquals(listOf("Tycoon", "Arena", "Doom"), (updates + here + others).map { it.app.name })
        assertEquals(listOf("Arena"), sections(all, " aREn ").toList().flatten().map { it.app.name })
        assertTrue(sections(all, "zzz").toList().flatten().isEmpty())
    }
}
