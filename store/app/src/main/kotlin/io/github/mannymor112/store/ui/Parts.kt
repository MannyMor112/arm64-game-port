package io.github.mannymor112.store.ui

import android.text.format.Formatter
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.github.mannymor112.store.Images
import io.github.mannymor112.store.R
import io.github.mannymor112.store.core.App
import io.github.mannymor112.store.core.Asset
import io.github.mannymor112.store.core.Failure
import io.github.mannymor112.store.core.Offer
import io.github.mannymor112.store.core.Phase
import io.github.mannymor112.store.core.Task
import io.github.mannymor112.store.core.spaceNeeded

val LocalImages = staticCompositionLocalOf<Images?> { null }

/** A picture from the catalog; a calm surface while it loads or when it cannot. */
@Composable
fun Picture(asset: Asset?, modifier: Modifier, maxWidth: Int, contentDescription: String?) {
    val images = LocalImages.current
    val bitmap by produceState(asset?.let { images?.cached(it, maxWidth) }, asset, images) {
        if (asset != null && images != null && value == null) value = images.load(asset, maxWidth)
    }
    Box(modifier.background(MaterialTheme.colorScheme.surfaceContainerHighest)) {
        bitmap?.let { Image(it.asImageBitmap(), contentDescription, Modifier.matchParentSize(), contentScale = ContentScale.Crop) }
    }
}

@Composable
fun size(bytes: Long): String = Formatter.formatShortFileSize(LocalContext.current, bytes)

fun androidName(sdk: Int): String = when (sdk) {
    in 0..29 -> "10"
    30 -> "11"
    31 -> "12"
    32 -> "12L"
    else -> (sdk - 20).toString()
}

@Composable
fun failureText(task: Task, app: App, firstInstall: Boolean): String = when (task.failure) {
    Failure.NETWORK -> stringResource(R.string.fail_network)
    Failure.SERVER -> stringResource(R.string.fail_server)
    Failure.SPACE -> stringResource(R.string.fail_space, size(spaceNeeded(app.release, 0, firstInstall)))
    Failure.CORRUPT -> stringResource(R.string.fail_corrupt)
    Failure.WRONG_APP -> stringResource(R.string.fail_wrong_app)
    Failure.CONFLICT -> stringResource(R.string.fail_conflict)
    Failure.INCOMPATIBLE -> stringResource(R.string.fail_incompatible)
    Failure.BLOCKED -> stringResource(R.string.fail_blocked)
    Failure.INVALID -> stringResource(R.string.fail_invalid)
    Failure.GONE -> stringResource(R.string.fail_gone)
    Failure.OTHER, null -> stringResource(R.string.fail_other)
}

@Composable
fun whyText(why: Offer.Unsupported.Why, app: App): String = when (why) {
    Offer.Unsupported.Why.ANDROID -> stringResource(R.string.why_android, androidName(app.release.minSdk))
    Offer.Unsupported.Why.CPU -> stringResource(R.string.why_cpu)
    Offer.Unsupported.Why.STORE -> stringResource(R.string.why_store)
}

/** The main button of an app, or its progress. [wide] on the game's page. */
@Composable
fun OfferButton(entry: Entry, handler: Handler, wide: Boolean, modifier: Modifier = Modifier) {
    val fill = if (wide) modifier.fillMaxWidth().heightIn(min = 52.dp) else modifier
    @Composable fun strong(text: Int) = Button({ handler.primary(entry) }, fill) { Text(stringResource(text), maxLines = 1) }
    @Composable fun calm(text: Int) = FilledTonalButton({ handler.primary(entry) }, fill) { Text(stringResource(text), maxLines = 1) }
    when (entry.offer) {
        Offer.Install -> strong(R.string.install)
        Offer.Update -> strong(R.string.update)
        Offer.Open -> calm(R.string.open)
        is Offer.Finish -> strong(R.string.finish)
        is Offer.Retry -> strong(R.string.retry)
        is Offer.Busy -> Progress(entry, entry.offer.task, handler, modifier.fillMaxWidth())
        is Offer.Unsupported, Offer.OtherSigner -> Unit // explained by OfferNote
    }
}

/** The sentence that belongs to the button, if there is something to explain. */
@Composable
fun OfferNote(entry: Entry, modifier: Modifier = Modifier) {
    val (text, bad) = when (val offer = entry.offer) {
        is Offer.Retry -> failureText(offer.task, entry.app, entry.installed == null) to true
        is Offer.Finish -> stringResource(if (offer.task.phase == Phase.CONFIRM) R.string.phase_confirm else R.string.phase_ready) to false
        is Offer.Unsupported -> whyText(offer.why, entry.app) to false
        Offer.OtherSigner -> stringResource(R.string.other_signer) to false
        else -> return
    }
    Text(
        text, modifier, style = MaterialTheme.typography.bodyMedium,
        color = if (bad) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

@Composable
private fun Progress(entry: Entry, task: Task, handler: Handler, modifier: Modifier) {
    val label = stringResource(
        when (task.phase) {
            Phase.DOWNLOADING -> R.string.phase_downloading
            Phase.VERIFYING -> R.string.phase_verifying
            Phase.INSTALLING -> R.string.phase_installing
            else -> R.string.phase_queued
        },
    )
    Column(modifier) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Column(Modifier.weight(1f)) {
                Text(label, Modifier.semantics { liveRegion = LiveRegionMode.Polite }, style = MaterialTheme.typography.labelLarge)
                if (task.total > 0 && task.done > 0) {
                    Text(
                        stringResource(R.string.progress_of, size(task.done), size(task.total)), maxLines = 1, overflow = TextOverflow.Ellipsis,
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
            // From here on Android has the file; cancelling happens in its own question.
            if (task.phase != Phase.INSTALLING) TextButton({ handler.cancel(entry) }) { Text(stringResource(R.string.cancel)) }
        }
        val bar = Modifier.fillMaxWidth().padding(top = 6.dp)
        if (task.phase == Phase.QUEUED || task.total <= 0) {
            LinearProgressIndicator(bar)
        } else {
            LinearProgressIndicator({ (task.done.toFloat() / task.total).coerceIn(0f, 1f) }, bar)
        }
    }
}

@Composable
fun Banner(text: String, warning: Boolean = false, modifier: Modifier = Modifier, action: @Composable () -> Unit = {}) {
    val colors = MaterialTheme.colorScheme
    Surface(
        modifier.fillMaxWidth(), RoundedCornerShape(14.dp),
        color = if (warning) colors.tertiaryContainer else colors.secondaryContainer,
        contentColor = if (warning) colors.onTertiaryContainer else colors.onSecondaryContainer,
    ) {
        Row(Modifier.padding(horizontal = 16.dp, vertical = 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(text, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
            action()
        }
    }
}
