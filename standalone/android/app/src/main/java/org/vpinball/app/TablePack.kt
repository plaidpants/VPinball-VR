package org.vpinball.app

import java.io.File
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

/**
 * A single file with all the tables, to move them to another version of the application or to another headset.
 *
 * It is a regular zip: a description of its content first, then the files of the tables folder. It is written and read as a stream, since
 * there would often not be enough space for a temporary copy.
 */
object TablePack {
    const val MANIFEST = "free-play-pinball.json"
    private const val FILES = "tables/"
    private const val BUFFER_SIZE = 1 shl 18
    private val json = Json { ignoreUnknownKeys = true }

    @Serializable data class PackedTable(val path: String, val name: String, val image: String = "", val createdAt: Long = 0)

    @Serializable data class Manifest(val version: Int = 1, val bytes: Long = 0, val tables: List<PackedTable> = emptyList())

    /** [files] are paths relative to [folder]. [onBytes] gets the size done so far, and can throw to stop. */
    fun write(output: OutputStream, manifest: Manifest, folder: File, files: List<String>, onBytes: (Long) -> Unit) {
        var done = 0L
        val buffer = ByteArray(BUFFER_SIZE)
        ZipOutputStream(output.buffered(BUFFER_SIZE)).use { zip ->
            zip.setLevel(1) // Tables are mostly made of compressed data already
            zip.putNextEntry(ZipEntry(MANIFEST))
            zip.write(json.encodeToString(Manifest.serializer(), manifest).toByteArray())
            zip.closeEntry()
            for (path in files) {
                val file = File(folder, path)
                zip.putNextEntry(ZipEntry(FILES + path).apply { time = file.lastModified() })
                file.inputStream().use { input ->
                    while (true) {
                        val count = input.read(buffer)
                        if (count < 0) break
                        zip.write(buffer, 0, count)
                        done += count
                        onBytes(done)
                    }
                }
                zip.closeEntry()
            }
        }
    }

    /** Null if this is not such a file. */
    fun readManifest(input: InputStream): Manifest? = ZipInputStream(input.buffered(BUFFER_SIZE)).use { readManifest(it) }

    private fun readManifest(zip: ZipInputStream): Manifest? =
        try {
            if (zip.nextEntry?.name == MANIFEST) json.decodeFromString(Manifest.serializer(), zip.readBytes().decodeToString()) else null
        } catch (_: Exception) {
            null
        }

    /**
     * [onFile] gets each file, with its path relative to the tables folder, and reads the ones it needs. [onBytes] gets the size done so
     * far, and can throw to stop.
     */
    fun read(input: InputStream, onFile: (path: String, content: InputStream) -> Unit, onBytes: (Long) -> Unit) {
        ZipInputStream(input.buffered(BUFFER_SIZE)).use { zip ->
            readManifest(zip) ?: throw IOException("This file was not made by Export Tables")
            var done = 0L
            val content =
                object : InputStream() {
                    private val single = ByteArray(1)

                    override fun read(): Int = if (read(single, 0, 1) < 0) -1 else single[0].toInt() and 0xFF

                    override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
                        val count = zip.read(buffer, offset, length)
                        if (count > 0) {
                            done += count
                            onBytes(done)
                        }
                        return count
                    }
                }
            val skipped = ByteArray(BUFFER_SIZE)
            while (true) {
                val entry = zip.nextEntry ?: break
                if (entry.isDirectory || !entry.name.startsWith(FILES)) continue
                val path = entry.name.removePrefix(FILES)
                if (!isSafe(path)) throw IOException("Unexpected file: $path")
                onFile(path, content)
                while (content.read(skipped, 0, skipped.size) >= 0) Unit // What was not needed
            }
        }
    }

    /** Whether it stays inside of the tables folder. */
    fun isSafe(path: String): Boolean = path.isNotEmpty() && '\\' !in path && path.split('/').none { it.isEmpty() || it == "." || it == ".." }
}
