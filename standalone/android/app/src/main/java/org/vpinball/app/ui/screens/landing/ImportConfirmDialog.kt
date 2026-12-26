package org.vpinball.app.ui.screens.landing

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import org.vpinball.app.ui.theme.VpxRed

/**
 * Table import confirmation prompt.
 *
 * Rendered as an inline overlay inside the menu composition, NOT a
 * [android.app.Dialog]: the VR shell tracks popup windows by wrapping the
 * context's WindowManager (see VrShell.TrackingContext), and the framework's
 * Dialog constructor (Window.setWindowManager) hard-casts that object to the
 * final WindowManagerImpl class, so a Dialog built from the shell context
 * crashes with a ClassCastException. An inline overlay is part of the shell's
 * own window, so input routes to it without any window tracking.
 */
@Composable
fun ImportConfirmDialog(filename: String?, onConfirm: () -> Unit, onDismiss: () -> Unit) {
    InlineMessage(title = "Confirm Import Table", text = "Import \"$filename\"?", onConfirm = onConfirm, onDismiss = onDismiss)
}

/** Without [onDismiss] there is only an OK button. */
@Composable
fun InlineMessage(title: String, text: String, confirmLabel: String = "OK", onConfirm: () -> Unit, onDismiss: (() -> Unit)? = null) {
    Box(modifier = Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.5f)).pointerInput(Unit) {}) {
        Surface(
            modifier = Modifier.align(Alignment.Center).padding(horizontal = 32.dp, vertical = 16.dp).widthIn(max = 480.dp),
            shape = RoundedCornerShape(16.dp),
            color = MaterialTheme.colorScheme.surfaceContainer,
        ) {
            Column(modifier = Modifier.padding(20.dp)) {
                Text(text = title, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                Spacer(modifier = Modifier.height(12.dp))
                // The text scrolls if needed, so the buttons are always visible
                Text(text = text, modifier = Modifier.weight(1f, fill = false).verticalScroll(rememberScrollState()))
                Spacer(modifier = Modifier.height(16.dp))
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                    if (onDismiss != null) {
                        MessageButton(label = "Cancel", onClick = onDismiss)
                        Spacer(modifier = Modifier.width(16.dp))
                    }
                    MessageButton(label = confirmLabel, onClick = onConfirm)
                }
            }
        }
    }
}

@Composable
private fun MessageButton(label: String, onClick: () -> Unit) {
    TextButton(onClick = onClick) {
        Text(text = label, color = Color.VpxRed, fontSize = MaterialTheme.typography.titleMedium.fontSize, fontWeight = FontWeight.SemiBold)
    }
}
