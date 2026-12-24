package org.vpinball.app.ui.screens.landing

import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.vpinball.app.R
import org.vpinball.app.Table
import org.vpinball.app.util.cachedThumbnail
import org.vpinball.app.util.drawWithGradient
import org.vpinball.app.util.loadThumbnail

@Composable
fun TableImageView(table: Table, modifier: Modifier = Modifier) {
    // Already loaded images are shown at once, instead of appearing one frame later each time they are scrolled into view
    val bitmap by
        produceState<ImageBitmap?>(table.cachedThumbnail(), table.uuid, table.image, table.modifiedAt) {
            value = table.cachedThumbnail() ?: withContext(Dispatchers.IO) { table.loadThumbnail() }
        }

    Box(modifier = modifier.fillMaxSize()) {
        val image = bitmap
        if (image != null) {
            Image(bitmap = image, contentDescription = null, modifier = Modifier.fillMaxSize(), contentScale = ContentScale.Fit, alignment = Alignment.Center)
        } else if (table.image.isEmpty()) {
            Image(
                painter = painterResource(R.drawable.img_table_placeholder),
                contentDescription = null,
                modifier = Modifier.fillMaxSize().drawWithGradient(),
                contentScale = ContentScale.Fit,
                alignment = Alignment.Center,
            )
        }
    }
}
