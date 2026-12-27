package io.github.mannymor112.store.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import io.github.mannymor112.store.R
import io.github.mannymor112.store.core.Asset
import io.github.mannymor112.store.core.Config
import io.github.mannymor112.store.core.Offer

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun DetailScreen(entry: Entry, handler: Handler, onBack: () -> Unit) {
    val app = entry.app
    val release = app.release
    var shot by rememberSaveable { mutableIntStateOf(-1) }
    var asking by rememberSaveable { mutableStateOf(false) }
    Scaffold(
        topBar = {
            TopAppBar(
                { Text(app.name, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                navigationIcon = { IconButton(onBack) { Icon(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.back)) } },
            )
        },
    ) { inner ->
        Box(Modifier.fillMaxSize().padding(top = inner.calculateTopPadding()), Alignment.TopCenter) {
            Column(
                Modifier.widthIn(max = 720.dp).verticalScroll(rememberScrollState()).padding(bottom = 32.dp + inner.calculateBottomPadding()),
                verticalArrangement = Arrangement.spacedBy(20.dp),
            ) {
                if (app.banner != null) Picture(app.banner, Modifier.fillMaxWidth().aspectRatio(2.048f), 1100, null)
                val side = Modifier.padding(horizontal = 20.dp)
                Row(side, Arrangement.spacedBy(16.dp), Alignment.CenterVertically) {
                    Picture(app.icon, Modifier.size(72.dp).clip(RoundedCornerShape(18.dp)), 280, null)
                    Column {
                        Text(app.name, style = MaterialTheme.typography.headlineMedium)
                        if (app.developer.isNotEmpty()) Text(app.developer, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
                Column(side, Arrangement.spacedBy(10.dp)) {
                    OfferButton(entry, handler, wide = true)
                    OfferNote(entry)
                    if (entry.installed != null && entry.offer !is Offer.Busy) {
                        OutlinedButton({ asking = true }, Modifier.fillMaxWidth()) { Text(stringResource(R.string.uninstall)) }
                    }
                }
                if (app.notice.isNotEmpty()) Banner(app.notice, warning = true, modifier = side)
                if (app.screenshots.isNotEmpty()) {
                    LazyRow(contentPadding = PaddingValues(horizontal = 20.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        itemsIndexed(app.screenshots) { i, asset ->
                            Picture(
                                asset,
                                Modifier.height(168.dp).aspectRatio(16f / 9).clip(RoundedCornerShape(14.dp)).clickable { shot = i },
                                800, asset.description.ifEmpty { stringResource(R.string.screenshot) },
                            )
                        }
                    }
                }
                if (release.changelog.isNotEmpty()) Section(R.string.whats_new, side) { Text(release.changelog) }
                if (app.description.isNotEmpty()) Section(R.string.about, side) { Text(app.description) }
                Section(R.string.details, side) {
                    Fact(R.string.d_version, release.versionName)
                    if (release.date.isNotEmpty()) Fact(R.string.d_date, release.date)
                    Fact(R.string.d_download, size(release.size))
                    if (release.extraBytes > 0) Fact(R.string.d_extra, size(release.extraBytes))
                    Fact(R.string.d_android, stringResource(R.string.d_android_value, androidName(release.minSdk)))
                    if (app.developer.isNotEmpty()) Fact(R.string.d_developer, app.developer)
                    if (app.porter.isNotEmpty()) Fact(R.string.d_porter, app.porter)
                }
                Section(R.string.licences, side) {
                    for (l in app.licences) Fact(l.what, l.id, l.url.takeIf { it.isNotEmpty() }?.let { { handler.link(it) } })
                    if (app.credits.isNotEmpty()) Text(app.credits, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                FlowRow(side, Arrangement.spacedBy(8.dp)) {
                    @Composable fun link(text: Int, url: String) {
                        if (url.isNotEmpty()) TextButton({ handler.link(url) }) { Text(stringResource(text)) }
                    }
                    link(R.string.source, app.sourceUrl)
                    link(R.string.licence_page, app.licencesUrl)
                    link(R.string.privacy, app.privacyUrl)
                    link(R.string.report, Config.ISSUES)
                }
            }
        }
    }
    if (shot >= 0) Gallery(app.screenshots, shot) { shot = -1 }
    if (asking) {
        AlertDialog(
            { asking = false },
            title = { Text(stringResource(R.string.uninstall_title, app.name)) },
            text = { Text(stringResource(R.string.uninstall_text)) },
            confirmButton = { TextButton({ asking = false; handler.uninstall(entry) }) { Text(stringResource(R.string.uninstall)) } },
            dismissButton = { TextButton({ asking = false }) { Text(stringResource(R.string.cancel)) } },
        )
    }
}

@Composable
private fun Section(title: Int, modifier: Modifier, content: @Composable () -> Unit) = Column(modifier, Arrangement.spacedBy(8.dp)) {
    Text(stringResource(title), Modifier.semantics { heading() }, style = MaterialTheme.typography.titleLarge)
    content()
}

@Composable
private fun Fact(name: Int, value: String) = Fact(stringResource(name), value)

@Composable
private fun Fact(name: String, value: String, onClick: (() -> Unit)? = null) = Column(if (onClick != null) Modifier.clickable(onClick = onClick) else Modifier) {
    Row(Modifier.fillMaxWidth().padding(vertical = 8.dp), Arrangement.spacedBy(16.dp)) {
        Text(name, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(
            value, Modifier.weight(1.4f), style = MaterialTheme.typography.bodyMedium,
            color = if (onClick != null) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface,
        )
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
}

@Composable
private fun Gallery(shots: List<Asset>, first: Int, onClose: () -> Unit) = Dialog(onClose, DialogProperties(usePlatformDefaultWidth = false)) {
    Surface(Modifier.fillMaxSize(), color = Color.Black, contentColor = Color.White) {
        Box {
            HorizontalPager(rememberPagerState(first) { shots.size }, Modifier.fillMaxSize()) { page ->
                Box(Modifier.fillMaxSize(), Alignment.Center) {
                    val asset = shots[page]
                    Picture(asset, Modifier.fillMaxWidth().aspectRatio(16f / 9), 1920, asset.description.ifEmpty { stringResource(R.string.screenshot) })
                }
            }
            IconButton(onClose, Modifier.align(Alignment.TopEnd).padding(24.dp)) { Icon(Icons.Default.Close, stringResource(R.string.close)) }
        }
    }
}
