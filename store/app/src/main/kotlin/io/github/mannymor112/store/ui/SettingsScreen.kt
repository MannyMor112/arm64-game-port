package io.github.mannymor112.store.ui

import android.text.format.DateUtils
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import io.github.mannymor112.store.BuildConfig
import io.github.mannymor112.store.R
import io.github.mannymor112.store.Settings
import io.github.mannymor112.store.core.Config

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SettingsScreen(
    values: Settings.Values,
    silentUpdates: Boolean,
    notificationsAllowed: Boolean,
    lastCheck: Long,
    handler: Handler,
    onBack: () -> Unit,
) = Scaffold(
    topBar = {
        TopAppBar(
            { Text(stringResource(R.string.settings)) },
            navigationIcon = { IconButton(onBack) { Icon(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.back)) } },
        )
    },
) { inner ->
    Column(Modifier.verticalScroll(rememberScrollState()).padding(inner).padding(bottom = 24.dp).widthIn(max = 720.dp)) {
        Title(R.string.s_updates)
        if (silentUpdates) {
            Toggle(R.string.s_auto, R.string.s_auto_about, values.autoUpdate) { handler.settings(values.copy(autoUpdate = it)) }
            Toggle(R.string.s_wifi, R.string.s_wifi_about, values.wifiOnly, values.autoUpdate) { handler.settings(values.copy(wifiOnly = it)) }
        } else {
            Text(stringResource(R.string.s_auto_about_old), Modifier.padding(horizontal = 20.dp, vertical = 8.dp))
        }
        Toggle(R.string.s_new, R.string.s_new_about, values.newGames) { handler.settings(values.copy(newGames = it)) }
        if (!notificationsAllowed) {
            Column(Modifier.fillMaxWidth().clickable { handler.notificationSettings() }.padding(horizontal = 20.dp, vertical = 14.dp)) {
                Text(stringResource(R.string.s_notifications), color = MaterialTheme.colorScheme.error)
                Text(stringResource(R.string.s_notifications_about), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
        Title(R.string.s_about)
        Column(Modifier.padding(horizontal = 20.dp), Arrangement.spacedBy(10.dp)) {
            Text(stringResource(R.string.s_version, BuildConfig.VERSION_NAME))
            val time = if (lastCheck == 0L) stringResource(R.string.s_never) else DateUtils.getRelativeTimeSpanString(lastCheck).toString()
            Text(stringResource(R.string.s_checked, time))
            Text(stringResource(R.string.s_privacy), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
            Text(stringResource(R.string.s_disclaimer), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Row(Modifier.padding(horizontal = 8.dp, vertical = 8.dp)) {
            TextButton({ handler.link(Config.WEBSITE) }) { Text(stringResource(R.string.website)) }
            TextButton({ handler.link(Config.ISSUES) }) { Text(stringResource(R.string.report)) }
        }
    }
}

@Composable
private fun Title(text: Int) = Text(
    stringResource(text), Modifier.padding(20.dp, 20.dp, 20.dp, 6.dp).semantics { heading() },
    style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.primary,
)

@Composable
private fun Toggle(title: Int, about: Int, on: Boolean, enabled: Boolean = true, onChange: (Boolean) -> Unit) = Row(
    Modifier.fillMaxWidth().toggleable(on, enabled, Role.Switch, onValueChange = onChange).alpha(if (enabled) 1f else 0.45f).padding(horizontal = 20.dp, vertical = 12.dp),
    Arrangement.spacedBy(16.dp), Alignment.CenterVertically,
) {
    Column(Modifier.weight(1f)) {
        Text(stringResource(title), style = MaterialTheme.typography.bodyLarge)
        Text(stringResource(about), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
    Switch(on, null, enabled = enabled)
}
