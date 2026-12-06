package dev.byteling.app.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

object Pal {
    val bg = Color(0xFF0B0718)
    val bar = Color(0xFF120A24)
    val panel = Color(0xFF160E2C)
    val edge = Color(0xFF3A2A6A)
    val text = Color(0xFFEFEAFF)
    val dim = Color(0xFF9A90C8)
    val acc = Color(0xFF5AF0FF)
    val gold = Color(0xFFFFD84A)
    val warn = Color(0xFFFF5A8A)
    val good = Color(0xFF7AFF9A)
}

private val scheme = darkColorScheme(
    primary = Pal.acc, onPrimary = Pal.bg, secondary = Pal.gold, onSecondary = Pal.bg,
    background = Pal.bg, onBackground = Pal.text, surface = Pal.panel, onSurface = Pal.text,
    surfaceVariant = Pal.bar, onSurfaceVariant = Pal.dim, error = Pal.warn, outline = Pal.edge,
    surfaceContainer = Pal.bar, surfaceContainerHigh = Pal.panel, secondaryContainer = Color(0xFF241848),
    onSecondaryContainer = Pal.text,
)

@Composable
fun BytelingTheme(content: @Composable () -> Unit) = MaterialTheme(colorScheme = scheme, content = content)

val Mono = FontFamily.Monospace

@Composable
fun Card(title: String? = null, modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    Column(
        modifier
            .fillMaxWidth()
            .padding(horizontal = 12.dp, vertical = 6.dp)
            .background(Pal.panel, RoundedCornerShape(12.dp))
            .border(1.dp, Pal.edge, RoundedCornerShape(12.dp))
            .padding(14.dp)
    ) {
        if (title != null) {
            Text(title, color = Pal.gold, fontFamily = Mono, fontWeight = FontWeight.Bold, fontSize = 15.sp)
            Spacer(Modifier.height(8.dp))
        }
        content()
    }
}
