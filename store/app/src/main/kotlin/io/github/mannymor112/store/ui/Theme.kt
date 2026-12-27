package io.github.mannymor112.store.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight

// The colours of the download site.
private val Dark = darkColorScheme(
    primary = Color(0xFF2DD4BF), onPrimary = Color(0xFF04201C),
    primaryContainer = Color(0xFF123F3A), onPrimaryContainer = Color(0xFFB6F5EB),
    secondary = Color(0xFF9DB0AB), onSecondary = Color(0xFF0B1012),
    secondaryContainer = Color(0xFF1D2C2F), onSecondaryContainer = Color(0xFFD7E3E0),
    background = Color(0xFF0B1012), onBackground = Color(0xFFE6EFED),
    surface = Color(0xFF0B1012), onSurface = Color(0xFFE6EFED),
    surfaceVariant = Color(0xFF172225), onSurfaceVariant = Color(0xFF9DB0AB),
    surfaceContainerLowest = Color(0xFF081012), surfaceContainerLow = Color(0xFF121B1D),
    surfaceContainer = Color(0xFF142023), surfaceContainerHigh = Color(0xFF1A272A), surfaceContainerHighest = Color(0xFF223035),
    outline = Color(0xFF6E827D), outlineVariant = Color(0xFF223035),
    error = Color(0xFFFFB4A9), errorContainer = Color(0xFF4A1F1A), onErrorContainer = Color(0xFFFFDAD4),
    tertiaryContainer = Color(0xFF3D2E0B), onTertiaryContainer = Color(0xFFFDE3A7),
)
private val Light = lightColorScheme(
    primary = Color(0xFF0B7A70), onPrimary = Color.White,
    primaryContainer = Color(0xFFCDF1EB), onPrimaryContainer = Color(0xFF053B36),
    secondary = Color(0xFF4F5F5B), onSecondary = Color.White,
    secondaryContainer = Color(0xFFE3EAE8), onSecondaryContainer = Color(0xFF0D1614),
    background = Color(0xFFF7F8F7), onBackground = Color(0xFF0D1614),
    surface = Color(0xFFF7F8F7), onSurface = Color(0xFF0D1614),
    surfaceVariant = Color(0xFFEEF1F0), onSurfaceVariant = Color(0xFF4F5F5B),
    surfaceContainerLowest = Color.White, surfaceContainerLow = Color.White,
    surfaceContainer = Color(0xFFF2F5F4), surfaceContainerHigh = Color(0xFFEAEEED), surfaceContainerHighest = Color(0xFFE1E7E5),
    outline = Color(0xFF7A8985), outlineVariant = Color(0xFFDBE2E0),
    error = Color(0xFFB3261E), errorContainer = Color(0xFFFCE4E0), onErrorContainer = Color(0xFF5C130D),
    tertiaryContainer = Color(0xFFFFF0CC), onTertiaryContainer = Color(0xFF573B00),
)

private val Type = Typography().run {
    copy(
        headlineMedium = headlineMedium.copy(fontWeight = FontWeight.Bold),
        titleLarge = titleLarge.copy(fontWeight = FontWeight.Bold),
        titleMedium = titleMedium.copy(fontWeight = FontWeight.SemiBold),
    )
}

@Composable
fun StoreTheme(content: @Composable () -> Unit) =
    MaterialTheme(colorScheme = if (isSystemInDarkTheme()) Dark else Light, typography = Type, content = content)
