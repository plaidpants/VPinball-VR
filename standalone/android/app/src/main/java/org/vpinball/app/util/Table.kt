package org.vpinball.app.util

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.util.LruCache
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import java.io.File
import java.io.FileOutputStream
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import org.vpinball.app.SAFFileSystem
import org.vpinball.app.Table
import org.vpinball.app.TableManager
import org.vpinball.app.VPinballManager
import org.vpinball.app.jni.VPinballLogLevel
import org.vpinball.app.jni.VPinballPath
import org.vpinball.app.ui.screens.landing.LandingScreenViewModel

private const val MAX_IMAGE_QUALITY = 80
private const val THUMBNAIL_CACHE_SIZE = 48 * 1024 * 1024 // Bytes
private const val THUMBNAIL_WIDTH = 320 // Pixels, close to the size of a table in the lists

private val thumbnailCache =
    object : LruCache<String, ImageBitmap>(THUMBNAIL_CACHE_SIZE) {
        override fun sizeOf(key: String, value: ImageBitmap) = value.width * value.height * 4
    }

val Table.baseFilename: String
    get() = fileName.substringBeforeLast('.', fileName)

fun Table.resetIni() {
    TableManager.getInstance().resetTableIni(this)

    CoroutineScope(Dispatchers.Main).launch { LandingScreenViewModel.triggerUpdateTable(this@resetIni) }
}

private val Table.imageCacheKey: String
    get() = "${uuid}_${image}_$modifiedAt"

fun Table.cachedThumbnail(): ImageBitmap? = if (image.isEmpty()) null else thumbnailCache.get(imageCacheKey)

/** The image of the table for the lists. Pictures are screenshots, many times larger than their size in a list. */
fun Table.loadThumbnail(): ImageBitmap? {
    if (image.isEmpty()) return null
    cachedThumbnail()?.let {
        return it
    }
    val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
    decodeImage(bounds)
    var sampling = 1
    while (bounds.outWidth / (2 * sampling) >= THUMBNAIL_WIDTH) sampling *= 2
    val bitmap = decodeImage(BitmapFactory.Options().apply { inSampleSize = sampling })?.asImageBitmap() ?: return null
    bitmap.prepareToDraw() // Uploaded in advance, to not delay the frame showing it first
    thumbnailCache.put(imageCacheKey, bitmap)
    return bitmap
}

fun Table.loadImage(): ImageBitmap? = if (image.isEmpty()) null else decodeImage(null)?.asImageBitmap()

private fun Table.decodeImage(options: BitmapFactory.Options?): Bitmap? =
    try {
        if (SAFFileSystem.isUsingSAF()) SAFFileSystem.openInputStream(image)?.use { BitmapFactory.decodeStream(it, null, options) }
        else BitmapFactory.decodeFile(imagePath, options)
    } catch (e: Exception) {
        VPinballManager.log(VPinballLogLevel.ERROR, "Failed to load image: ${e.message}")
        null
    }

suspend fun Table.updateImage(bitmap: Bitmap) {
    val cacheDir = VPinballManager.getCacheDir()
    val tempFile = File(cacheDir, "temp_image_${uuid}.jpg")

    try {
        FileOutputStream(tempFile).use { outputStream -> bitmap.compress(Bitmap.CompressFormat.JPEG, MAX_IMAGE_QUALITY, outputStream) }
        TableManager.getInstance().setTableImage(this, tempFile.absolutePath)
    } finally {
        tempFile.delete()
    }
}

suspend fun Table.resetImage() {
    TableManager.getInstance().setTableImage(this, "")
}

fun Table.hasScriptFile(): Boolean {
    val tablesPath = VPinballManager.getPath(VPinballPath.TABLES)
    val scriptRelativePath = path.substringBeforeLast('.') + ".vbs"
    val scriptFullPath =
        if (SAFFileSystem.isUsingSAF()) {
            "$tablesPath$scriptRelativePath"
        } else {
            java.io.File(tablesPath, scriptRelativePath).absolutePath
        }

    return if (SAFFileSystem.isUsingSAF()) {
        SAFFileSystem.exists(scriptRelativePath)
    } else {
        java.io.File(scriptFullPath).exists()
    }
}

fun Table.hasIniFile(): Boolean {
    return if (SAFFileSystem.isUsingSAF()) {
        val iniRelativePath = path.substringBeforeLast('.') + ".ini"
        SAFFileSystem.exists(iniRelativePath)
    } else {
        java.io.File(iniPath).exists()
    }
}
