package org.vpinball.app.ui.screens.common

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp

/**
 * Choices shown on top of the current screen, to be placed last in a Box filling it.
 *
 * Replaces ModalBottomSheet, which opens a Dialog: from the VR shell's tracking context this crashes (Window.setWindowManager casts to the final
 * WindowManagerImpl).
 */
@Composable
fun InlineSheet(onDismissRequest: () -> Unit, content: @Composable ColumnScope.() -> Unit) {
    BackHandler(onBack = onDismissRequest)
    Box(
        modifier = Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.6f)).pointerInput(Unit) { detectTapGestures { onDismissRequest() } },
        contentAlignment = Alignment.Center,
    ) {
        Surface(
            // Takes the taps between the buttons, which would close the sheet otherwise
            modifier = Modifier.padding(horizontal = 24.dp).widthIn(max = 480.dp).fillMaxWidth().pointerInput(Unit) { detectTapGestures {} },
            shape = RoundedCornerShape(16.dp),
            color = MaterialTheme.colorScheme.surface,
        ) {
            Column(modifier = Modifier.padding(16.dp), content = content)
        }
    }
}
