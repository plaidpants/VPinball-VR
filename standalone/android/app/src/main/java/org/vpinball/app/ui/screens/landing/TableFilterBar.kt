package org.vpinball.app.ui.screens.landing

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.input.TextFieldState
import androidx.compose.foundation.text.input.clearText
import androidx.compose.foundation.text.input.delete
import androidx.compose.foundation.text.input.placeCursorAtEnd
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.LocalMinimumInteractiveComponentSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.InterceptPlatformTextInput
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.awaitCancellation
import org.vpinball.app.BuildConfig
import org.vpinball.app.ui.theme.DarkBlack
import org.vpinball.app.ui.theme.DarkGrey
import org.vpinball.app.ui.theme.VpxRed

/** Quick filters: VR, manufacturers and decades. Only the ones matching at least one table are given in [available]. */
@Composable
fun TableFilterChips(available: List<Pair<TableTag, Int>>, selected: Set<TableTag>, onToggle: (TableTag) -> Unit, modifier: Modifier = Modifier) {
    // On several lines rather than scrolling sideways, which is impractical with a VR controller and hides the last ones
    CompositionLocalProvider(LocalMinimumInteractiveComponentSize provides 40.dp) {
        FlowRow(
            modifier = modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            available.forEach { (tag, count) ->
                FilterChip(
                    selected = tag in selected,
                    onClick = { onToggle(tag) },
                    label = { Text("${tag.label}  $count", maxLines = 1) },
                    colors =
                        FilterChipDefaults.filterChipColors(
                            containerColor = Color.DarkBlack,
                            labelColor = Color.LightGray,
                            selectedContainerColor = Color.VpxRed,
                            selectedLabelColor = Color.White,
                        ),
                )
            }
        }
    }
}

/** The menu of the headset is displayed on a virtual screen, where the system keyboard does not show up: use [VrKeyboard] there. */
val useVrKeyboard = BuildConfig.IS_VR

/** Prevents text fields from requesting the system keyboard when using ours. */
@OptIn(ExperimentalComposeUiApi::class)
@Composable
fun WithVrKeyboard(content: @Composable () -> Unit) {
    if (useVrKeyboard) InterceptPlatformTextInput(interceptor = { _, _ -> awaitCancellation() }, content = content) else content()
}

private val keyboardRows = listOf("1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM")

private val linkSymbols = listOf("-", "_", ".", "/", ":", "%")
val nameSymbols = listOf("-", "_", ".", ",", "'", "&", "!", "(", ")")
val addressSymbols = listOf("-", ".")

/** A small keyboard. Without [symbols] it is meant for searching: upper and lower case are the same. */
@Composable
fun VrKeyboard(state: TextFieldState, onDone: () -> Unit, modifier: Modifier = Modifier, forLinks: Boolean = false, symbols: List<String> = if (forLinks) linkSymbols else emptyList()) {
    var isUpper by remember { mutableStateOf(false) }
    Column(
        modifier =
            modifier
                .clip(RoundedCornerShape(topStart = 16.dp, topEnd = 16.dp))
                .background(Color.DarkBlack)
                .pointerInput(Unit) {} // Do not select what is behind
                .padding(12.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        keyboardRows.forEach { row ->
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                row.forEach { char -> Key(if (symbols.isNotEmpty() && !isUpper) char.lowercase() else char.toString()) { state.type(if (isUpper) char.toString() else char.lowercase()) } }
                if (row == keyboardRows.first()) Key("Delete", width = 96.dp) { state.deleteLast() }
            }
        }
        if (symbols.isNotEmpty()) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Key(if (isUpper) "abc" else "ABC", width = 96.dp) { isUpper = !isUpper }
                symbols.forEach { char -> Key(char) { state.type(char) } }
                if (forLinks) Key("https://", width = 110.dp) { state.type("https://") }
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Key("Clear", width = 96.dp) { state.clearText() }
            Key("Space", width = 280.dp) { state.type(" ") }
            Key("Done", width = 96.dp, color = Color.VpxRed, onClick = onDone)
        }
    }
}

private fun TextFieldState.type(text: String) = edit {
    append(text)
    placeCursorAtEnd()
}

private fun TextFieldState.deleteLast() = edit {
    if (length > 0) delete(length - 1, length)
    placeCursorAtEnd()
}

@Composable
private fun Key(label: String, width: Dp = 52.dp, color: Color = Color.DarkGrey, onClick: () -> Unit) {
    Box(
        modifier = Modifier.widthIn(min = 40.dp).width(width).height(44.dp).clip(RoundedCornerShape(8.dp)).background(color).clickable(onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(label, color = Color.White, style = MaterialTheme.typography.titleMedium, maxLines = 1)
    }
}
