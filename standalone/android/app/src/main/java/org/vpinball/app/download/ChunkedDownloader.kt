package org.vpinball.app.download

import java.io.File
import java.io.IOException
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.atomic.AtomicLong
import kotlin.math.min
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * Downloads a file over a few connections at once, since some servers (like archive.org) limit the speed of each of them.
 *
 * The file is split in chunks. Finished ones are recorded next to the partial file, so an interrupted download (headset put to sleep,
 * application closed, network lost) continues where it was. Loss of the network is not an error: it retries until it is back or cancelled.
 *
 * Without any Android dependency, so that it can be tested on a computer.
 */
class ChunkedDownloader(
    private val maxConnections: Int = 4,
    private val chunkSize: Long = 4L * 1024 * 1024,
    private val retryDelayMs: Long = 2000,
    private val maxRetryDelayMs: Long = 20000,
    private val timeoutMs: Int = 30000,
    /** Number of connections which may be used now, re-evaluated while downloading. */
    private val allowedConnections: () -> Int = { maxConnections },
    /** Called when waiting before another attempt, with a short description of the reason. */
    private val onRetry: (String) -> Unit = {},
) {
    class HttpException(val code: Int, fileName: String) : IOException("HTTP $code for $fileName")

    private class RangesNotSupportedException : IOException("The server does not support partial downloads")

    private val connections: MutableSet<HttpURLConnection> = ConcurrentHashMap.newKeySet()

    /** Stops network transfers right away. To be called after having cancelled the coroutine. */
    fun abort() = connections.forEach { runCatching { it.disconnect() } }

    /** [size] is the expected size, or 0 if unknown. [onBytes] is called regularly with the number of bytes received so far. */
    suspend fun download(url: String, dest: File, size: Long, md5: String? = null, onBytes: (Long) -> Unit = {}) =
        withContext(Dispatchers.IO) {
            if (size > 0 && dest.length() == size) { // Already complete, as it is only given its final name at the end
                onBytes(size)
                return@withContext
            }
            dest.parentFile?.mkdirs()
            val part = File(dest.path + ".part")
            val state = File(dest.path + ".chunks")
            var attempt = 1
            while (true) {
                try {
                    if (size > chunkSize) downloadChunks(url, part, state, size, onBytes) else downloadSingle(url, part, size, onBytes)
                } catch (_: RangesNotSupportedException) {
                    state.delete()
                    downloadSingle(url, part, size, onBytes)
                }
                if (md5.isNullOrEmpty() || md5Of(part).equals(md5, true)) break
                part.delete()
                state.delete()
                if (attempt++ >= 2) throw IOException("${dest.name} was damaged during the download")
                onRetry("The file was damaged, downloading it again")
            }
            if (!part.renameTo(dest)) throw IOException("Could not store ${dest.name}")
            state.delete()
            onBytes(dest.length())
        }

    private suspend fun downloadChunks(url: String, part: File, state: File, size: Long, onBytes: (Long) -> Unit) {
        val header = "$size $chunkSize $url"
        val lines = if (part.length() == size && state.exists()) state.readLines() else emptyList()
        val count = ((size + chunkSize - 1) / chunkSize).toInt()
        // The last line may be incomplete if the application was killed while writing it: '.' marks the end of each of them
        val done =
            if (lines.firstOrNull() == header) lines.drop(1).filter { it.endsWith(".") }.mapNotNull { it.dropLast(1).toIntOrNull() }.filter { it in 0 until count }.toMutableSet()
            else mutableSetOf()
        state.writeText((listOf(header) + done.map { "$it." }).joinToString("\n", postfix = "\n"))
        RandomAccessFile(part, "rw").use { it.setLength(size) }

        fun chunkLength(i: Int) = min(chunkSize, size - i * chunkSize)
        val received = AtomicLong(done.sumOf { chunkLength(it) })
        val pending = ConcurrentLinkedQueue((0 until count).filter { it !in done })
        val lock = Any()

        coroutineScope {
            val reporter = launch {
                while (true) {
                    onBytes(received.get())
                    delay(500)
                }
            }
            val workers =
                List(min(maxConnections, pending.size)) { worker ->
                    launch {
                        try {
                            while (true) {
                                while (worker > 0 && worker >= allowedConnections() && pending.isNotEmpty()) delay(500)
                                val chunk = pending.poll() ?: break
                                fetchRange(url, part, chunk * chunkSize, chunkLength(chunk), received)
                                synchronized(lock) { state.appendText("$chunk.\n") }
                            }
                        } catch (e: Throwable) {
                            abort() // Do not let the other workers wait for the network when this one failed
                            throw e
                        }
                    }
                }
            workers.forEach { it.join() }
            reporter.cancel()
        }
    }

    private suspend fun fetchRange(url: String, part: File, start: Long, length: Long, received: AtomicLong) {
        var offset = 0L
        retrying(url) { reportProgress ->
            transfer(url, start + offset, start + length - 1) { connection ->
                when (connection.responseCode) {
                    206 -> Unit
                    200 -> throw RangesNotSupportedException()
                    else -> throw HttpException(connection.responseCode, nameOf(url))
                }
                RandomAccessFile(part, "rw").use { output ->
                    output.seek(start + offset)
                    val buffer = ByteArray(128 * 1024)
                    connection.inputStream.use { input ->
                        while (offset < length) {
                            currentCoroutineContext().ensureActive()
                            val n = input.read(buffer, 0, min(buffer.size.toLong(), length - offset).toInt())
                            if (n < 0) throw IOException("Connection closed")
                            output.write(buffer, 0, n)
                            offset += n
                            received.addAndGet(n.toLong())
                            reportProgress()
                        }
                    }
                }
            }
        }
    }

    private suspend fun downloadSingle(url: String, part: File, size: Long, onBytes: (Long) -> Unit) =
        retrying(url) { _ ->
            transfer(url, 0, -1) { connection ->
                if (connection.responseCode != 200) throw HttpException(connection.responseCode, nameOf(url))
                var total = 0L
                var lastReport = 0L
                part.outputStream().use { output ->
                    val buffer = ByteArray(128 * 1024)
                    connection.inputStream.use { input ->
                        while (true) {
                            currentCoroutineContext().ensureActive()
                            val n = input.read(buffer)
                            if (n < 0) break
                            output.write(buffer, 0, n)
                            total += n
                            if (total - lastReport >= 512 * 1024) {
                                lastReport = total
                                onBytes(total)
                            }
                        }
                    }
                }
                val expected = connection.getHeaderField("Content-Length")?.toLongOrNull() ?: size
                if (expected > 0 && total != expected) throw IOException("Connection closed")
            }
        }

    /** Temporary server errors are retried a few times, network errors until it works. */
    private suspend fun retrying(url: String, block: suspend (reportProgress: () -> Unit) -> Unit) {
        var failures = 0
        while (true) {
            try {
                return block { failures = 0 }
            } catch (e: IOException) {
                currentCoroutineContext().ensureActive() // Aborting the transfer to cancel it surfaces as a network error
                if (e is RangesNotSupportedException) throw e
                failures++
                if (e is HttpException) {
                    if ((e.code < 500 && e.code != 429 && e.code != 408) || failures >= 8) throw e
                    onRetry("The server is busy, trying again")
                } else {
                    if (e is java.io.FileNotFoundException || e.message?.contains("ENOSPC") == true) throw e
                    if (failures > 1) onRetry("Waiting for the network")
                }
                delay(min(retryDelayMs * failures, maxRetryDelayMs))
            }
        }
    }

    private suspend fun transfer(url: String, from: Long, to: Long, block: suspend (HttpURLConnection) -> Unit) {
        val connection = URL(url).openConnection() as HttpURLConnection
        connections.add(connection)
        try {
            currentCoroutineContext().ensureActive()
            connection.connectTimeout = timeoutMs
            connection.readTimeout = timeoutMs
            connection.setRequestProperty("Accept-Encoding", "identity")
            connection.setRequestProperty("User-Agent", "VPinball-VR table downloader")
            if (to >= 0) connection.setRequestProperty("Range", "bytes=$from-$to")
            block(connection)
        } finally {
            connections.remove(connection)
            runCatching { connection.disconnect() }
        }
    }

    private suspend fun md5Of(file: File): String {
        val digest = MessageDigest.getInstance("MD5")
        file.inputStream().use { input ->
            val buffer = ByteArray(1024 * 1024)
            while (true) {
                currentCoroutineContext().ensureActive()
                val n = input.read(buffer)
                if (n < 0) break
                digest.update(buffer, 0, n)
            }
        }
        return digest.digest().joinToString("") { "%02x".format(it) }
    }

    private fun nameOf(url: String) = java.net.URLDecoder.decode(url.substringAfterLast('/'), "UTF-8")
}
