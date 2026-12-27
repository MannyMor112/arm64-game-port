package io.github.mannymor112.store.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyGridScope
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Clear
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.github.mannymor112.store.CatalogRepository.Problem
import io.github.mannymor112.store.R
import io.github.mannymor112.store.core.Config
import io.github.mannymor112.store.core.Offer

private const val SEARCH_FROM = 6

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun HomeScreen(
    state: HomeState,
    handler: Handler,
    onOpen: (Entry) -> Unit,
    onSettings: () -> Unit,
    grid: LazyGridState = rememberLazyGridState(),
) {
    var query by rememberSaveable { mutableStateOf("") }
    val scroll = TopAppBarDefaults.pinnedScrollBehavior()
    Scaffold(
        Modifier.nestedScroll(scroll.nestedScrollConnection),
        topBar = {
            TopAppBar(
                title = { Text(stringResource(R.string.app_name), fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                actions = {
                    IconButton(handler::refresh, enabled = !state.loading) { Icon(Icons.Default.Refresh, stringResource(R.string.refresh)) }
                    IconButton(onSettings) { Icon(Icons.Default.Settings, stringResource(R.string.settings)) }
                },
                scrollBehavior = scroll,
            )
        },
    ) { inner ->
        PullToRefreshBox(state.loading && state.entries.isNotEmpty(), handler::refresh, Modifier.padding(top = inner.calculateTopPadding()).fillMaxSize()) {
            if (state.entries.isEmpty()) {
                Empty(state, handler)
                return@PullToRefreshBox
            }
            val (updates, installed, others) = sections(state.entries, query)
            LazyVerticalGrid(
                GridCells.Adaptive(320.dp), Modifier.fillMaxSize(), grid,
                contentPadding = PaddingValues(16.dp, 8.dp, 16.dp, 24.dp + inner.calculateBottomPadding()),
                horizontalArrangement = Arrangement.spacedBy(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp),
            ) {
                state.store?.takeIf { it.updatable }?.let { store -> wide("store") { StoreUpdate(store, handler) } }
                state.problem?.let { wide("problem") { ProblemBanner(it, handler) } }
                if (state.entries.size >= SEARCH_FROM) wide("search") { Search(query) { query = it } }
                section(R.string.section_updates, updates, handler, onOpen) {
                    val ready = updates.filter { it.offer == Offer.Update }
                    if (ready.size > 1) TextButton({ handler.updateAll(ready) }) { Text(stringResource(R.string.update_all)) }
                }
                section(R.string.section_installed, installed, handler, onOpen)
                section(R.string.section_games, others, handler, onOpen)
                if (updates.isEmpty() && installed.isEmpty() && others.isEmpty()) {
                    wide("nothing") { Text(stringResource(R.string.nothing_found, query.trim()), Modifier.padding(8.dp)) }
                }
            }
        }
    }
}

private fun LazyGridScope.wide(key: String, content: @Composable () -> Unit) = item(key, { GridItemSpan(maxLineSpan) }) { content() }

private fun LazyGridScope.section(title: Int, entries: List<Entry>, handler: Handler, onOpen: (Entry) -> Unit, action: @Composable () -> Unit = {}) {
    if (entries.isEmpty()) return
    wide("title$title") {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(stringResource(title), Modifier.weight(1f).semantics { heading() }.padding(vertical = 4.dp), style = MaterialTheme.typography.titleLarge)
            action()
        }
    }
    items(entries, { it.app.id }) { GameCard(it, handler) { onOpen(it) } }
}

@Composable
private fun GameCard(entry: Entry, handler: Handler, onOpen: () -> Unit) {
    val app = entry.app
    Card(onOpen, shape = RoundedCornerShape(20.dp), colors = CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.surfaceContainerLow)) {
        if (app.banner != null) Picture(app.banner, Modifier.fillMaxWidth().aspectRatio(2.048f), 1100, null)
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Picture(app.icon, Modifier.size(52.dp).clip(RoundedCornerShape(13.dp)), 200, null)
                Column(Modifier.weight(1f)) {
                    Text(app.name, style = MaterialTheme.typography.titleMedium, maxLines = 2, overflow = TextOverflow.Ellipsis)
                    Text(
                        listOf(app.category, size(app.release.size)).filter { it.isNotEmpty() }.joinToString(" · "),
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis,
                    )
                }
                if (entry.offer !is Offer.Busy && entry.offer !is Offer.Finish) OfferButton(entry, handler, wide = false)
            }
            if (entry.offer is Offer.Busy) OfferButton(entry, handler, wide = false)
            OfferNote(entry)
            if (entry.offer is Offer.Finish) OfferButton(entry, handler, wide = true)
            if (app.summary.isNotEmpty()) {
                Text(app.summary, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
    }
}

@Composable
private fun StoreUpdate(entry: Entry, handler: Handler) = Card(
    shape = RoundedCornerShape(20.dp),
    colors = CardDefaults.cardColors(MaterialTheme.colorScheme.primaryContainer, MaterialTheme.colorScheme.onPrimaryContainer),
) {
    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Text(stringResource(R.string.store_update_title), style = MaterialTheme.typography.titleMedium)
        Text(stringResource(R.string.store_update_text, entry.app.release.versionName), style = MaterialTheme.typography.bodyMedium)
        if (entry.app.release.changelog.isNotEmpty()) Text(entry.app.release.changelog, style = MaterialTheme.typography.bodyMedium)
        OfferNote(entry)
        OfferButton(entry, handler, wide = false)
    }
}

@Composable
private fun ProblemBanner(problem: Problem, handler: Handler) = when (problem) {
    Problem.OFFLINE -> Banner(stringResource(R.string.offline))
    Problem.UNTRUSTED -> Banner(stringResource(R.string.untrusted), warning = true)
    Problem.STORE_TOO_OLD -> Banner(stringResource(R.string.store_too_old), warning = true) {
        TextButton({ handler.link(Config.WEBSITE) }) { Text(stringResource(R.string.website)) }
    }
}

@Composable
private fun Search(query: String, onChange: (String) -> Unit) = OutlinedTextField(
    query, onChange, Modifier.fillMaxWidth(), singleLine = true, shape = RoundedCornerShape(16.dp),
    placeholder = { Text(stringResource(R.string.search)) },
    leadingIcon = { Icon(Icons.Default.Search, null) },
    trailingIcon = { if (query.isNotEmpty()) IconButton({ onChange("") }) { Icon(Icons.Default.Clear, stringResource(R.string.close)) } },
)

@Composable
private fun Empty(state: HomeState, handler: Handler) = Box(Modifier.fillMaxSize().padding(32.dp), Alignment.Center) {
    if (state.loading) {
        CircularProgressIndicator()
        return@Box
    }
    Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(16.dp)) {
        val text = when (state.problem) {
            Problem.OFFLINE -> R.string.offline_empty
            Problem.UNTRUSTED -> R.string.untrusted
            Problem.STORE_TOO_OLD -> R.string.store_too_old
            null -> R.string.no_games
        }
        Text(stringResource(text), textAlign = TextAlign.Center)
        if (state.problem == Problem.STORE_TOO_OLD) {
            Button({ handler.link(Config.WEBSITE) }) { Text(stringResource(R.string.website)) }
        } else {
            Button(handler::refresh) { Text(stringResource(R.string.retry)) }
        }
    }
}
