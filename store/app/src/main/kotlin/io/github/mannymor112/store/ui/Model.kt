package io.github.mannymor112.store.ui

import io.github.mannymor112.store.CatalogRepository.Problem
import io.github.mannymor112.store.Settings
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.Installed
import io.github.mannymor112.store.core.Offer
import io.github.mannymor112.store.core.hasUpdate

/** One app with everything a screen needs to know about it. */
data class Entry(val app: App, val installed: Installed?, val offer: Offer) {
    val updatable get() = hasUpdate(app, installed)
}

data class HomeState(
    val entries: List<Entry>,
    val store: Entry?,
    val loading: Boolean,
    val problem: Problem?,
)

/** Everything the screens can ask for. The activity does it; tests record it. */
interface Handler {
    fun primary(entry: Entry)
    fun cancel(entry: Entry)
    fun uninstall(entry: Entry)
    fun updateAll(entries: List<Entry>)
    fun refresh()
    fun link(url: String)
    fun settings(values: Settings.Values)
    fun notificationSettings()
}

/** Updates first, then installed games, then the rest; within a group the order of the catalog. */
fun sections(entries: List<Entry>, query: String): Triple<List<Entry>, List<Entry>, List<Entry>> {
    val words = query.trim().lowercase().split(' ').filter { it.isNotEmpty() }
    val found = entries.filter { e ->
        val text = with(e.app) { "$name $summary $developer $category" }.lowercase()
        words.all(text::contains)
    }
    val (updates, rest) = found.partition { it.updatable }
    val (installed, others) = rest.partition { it.installed != null }
    return Triple(updates, installed, others)
}
