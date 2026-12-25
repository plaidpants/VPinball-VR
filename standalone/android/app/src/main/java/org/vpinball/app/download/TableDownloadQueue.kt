package org.vpinball.app.download

import android.content.Context
import java.io.File
import java.util.concurrent.TimeUnit
import javax.xml.parsers.DocumentBuilderFactory
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import org.vpinball.app.TableManager
import org.vpinball.app.VPinballManager
import org.vpinball.app.jni.VPinballLogLevel
import org.vpinball.app.jni.VPinballStatus

/** One table folder of the collection chosen by the user. */
data class ArchiveTableEntry(
    val name: String,
    val vpxPath: String,
    val vpxSize: Long,
    val vpxMd5: String?,
    val b2sPath: String?,
    val b2sSize: Long,
    val b2sMd5: String?,
) {
    val totalSize: Long
        get() = vpxSize + b2sSize

    /** Name given to the table when it is imported (see TableManager). */
    val importedName: String
        get() = File(vpxPath).nameWithoutExtension.replace("_", " ")
}

enum class DownloadState {
    WAITING,
    DOWNLOADING,
    IMPORTING,
    READY,
    FAILED,
}

data class QueuedTable(val entry: ArchiveTableEntry, val state: DownloadState = DownloadState.WAITING, val message: String = "")

/** Progress of the table being downloaded. [bytesPerSecond] is 0 until it is known. */
data class DownloadProgress(val receivedBytes: Long, val totalBytes: Long, val bytesPerSecond: Long) {
    val fraction: Float
        get() = if (totalBytes > 0) (receivedBytes.toFloat() / totalBytes).coerceIn(0f, 1f) else 0f
}

/**
 * Downloads and imports tables one after the other. It lives as long as the application (not as the downloader screen) and goes on while
 * playing. The waiting tables are remembered, so they continue the next time the application is opened.
 */
object TableDownloadQueue {
    private const val PREFS = "table_downloads"
    private const val PREFS_QUEUE = "queue"
    private const val CONNECTIONS = 4
    private const val CONNECTIONS_WHILE_PLAYING = 2
    private const val DELAY_AFTER_GAME_MS = 10000L

    private lateinit var context: Context
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate) // Everything but transfers runs on the main thread
    private val prefs by lazy { context.getSharedPreferences(PREFS, Context.MODE_PRIVATE) }
    // Not in the cache folder: Android empties it at any time to get some space, even while downloading
    private val workDir by lazy { File(context.noBackupFilesDir, "archive_download") }

    private val _source = MutableStateFlow<TableSource?>(null)
    val source: StateFlow<TableSource?> = _source.asStateFlow()

    private val _entries = MutableStateFlow<List<ArchiveTableEntry>>(emptyList())
    val entries: StateFlow<List<ArchiveTableEntry>> = _entries.asStateFlow()

    private val _isLoading = MutableStateFlow(false)
    val isLoading: StateFlow<Boolean> = _isLoading.asStateFlow()

    private val _status = MutableStateFlow("")
    val status: StateFlow<String> = _status.asStateFlow()

    /** Tables which were selected, in download order, including the ones finished since the application was started. */
    private val _queue = MutableStateFlow<List<QueuedTable>>(emptyList())
    val queue: StateFlow<List<QueuedTable>> = _queue.asStateFlow()

    private val _progress = MutableStateFlow<DownloadProgress?>(null)
    val progress: StateFlow<DownloadProgress?> = _progress.asStateFlow()

    // ROM and NVRAM files in the collection, keyed by lower-case ROM name.
    private val roms = mutableMapOf<String, String>()
    private val nvrams = mutableMapOf<String, String>()

    private var worker: Job? = null // Goes through the queue
    private var current: Job? = null // Table being downloaded

    private val downloader =
        ChunkedDownloader(
            maxConnections = CONNECTIONS,
            // Leave some resources to the game
            allowedConnections = { if (VPinballManager.isGameActive()) CONNECTIONS_WHILE_PLAYING else CONNECTIONS },
            onRetry = { reason -> _status.value = "$reason..." },
        )

    fun initialize(context: Context) {
        this.context = context.applicationContext
        TableSource.initialize(this.context)
        _source.value = TableSource.current
    }

    /** Continue the downloads that were interrupted when the application was closed, if any. */
    fun resume() {
        if (savedQueue().isNotEmpty()) loadIndex()
    }

    /** Use the tables of another link. Returns false if it is not supported, or if a table is being downloaded from the current one. */
    fun setSource(link: String): Boolean {
        val source = TableSource.parse(link) ?: return false
        if (_queue.value.any { it.state == DownloadState.DOWNLOADING || it.state == DownloadState.IMPORTING }) return false
        if (source == _source.value && _entries.value.isNotEmpty()) return true
        clearWaiting()
        indexJob?.cancel()
        _isLoading.value = false
        _entries.value = emptyList()
        TableSource.set(source)
        _source.value = source
        loadIndex()
        return true
    }

    private var indexJob: Job? = null

    fun loadIndex() {
        val source = _source.value ?: return
        if (_entries.value.isNotEmpty() || _isLoading.value) return
        _isLoading.value = true
        indexJob = scope.launch {
            _status.value = "Fetching table list..."
            try {
                val list = withContext(Dispatchers.IO) { fetchIndex(source) }
                if (_source.value != source) return@launch
                _entries.value = list
                _status.value = if (list.isEmpty()) "No table found at this link." else "${list.size} tables. Select the ones to download."
                val byName = list.associateBy { it.name }
                savedQueue().mapNotNull { byName[it] }.forEach { enqueue(it) }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                VPinballManager.log(VPinballLogLevel.ERROR, "Table list failed: $e")
                _status.value = "Could not load the table list: ${describe(e)}"
            } finally {
                if (_source.value == source) _isLoading.value = false
            }
        }
    }

    /** Adds a table to the queue, or removes it if it is still waiting. */
    fun toggle(entry: ArchiveTableEntry) {
        when (_queue.value.find { it.entry.name == entry.name }?.state) {
            null,
            DownloadState.READY,
            DownloadState.FAILED -> enqueue(entry)
            DownloadState.WAITING -> remove(entry)
            DownloadState.DOWNLOADING,
            DownloadState.IMPORTING -> Unit
        }
    }

    private fun enqueue(entry: ArchiveTableEntry) {
        _queue.update { list -> list.filter { it.entry.name != entry.name } + QueuedTable(entry) }
        saveQueue()
        if (worker?.isActive != true) worker = scope.launch { processQueue() }
    }

    private fun remove(entry: ArchiveTableEntry) {
        _queue.update { list -> list.filter { it.entry.name != entry.name } }
        saveQueue()
    }

    /** Stops the current download and goes on with the next table. */
    fun cancelCurrent() {
        if (_queue.value.none { it.state == DownloadState.DOWNLOADING }) return // Too late once importing
        _status.value = "Cancelling..."
        current?.cancel()
        downloader.abort()
    }

    /** Removes the tables which are not being downloaded yet. */
    fun clearWaiting() {
        _queue.update { list -> list.filter { it.state != DownloadState.WAITING } }
        saveQueue()
    }

    private suspend fun processQueue() {
        withContext(Dispatchers.IO) { // Partial downloads of tables which are not in the queue anymore
            val used = _queue.value.map { dirFor(it.entry).name }.toSet()
            workDir.listFiles()?.filter { it.name !in used }?.forEach { it.deleteRecursively() }
        }
        while (true) {
            val entry = _queue.value.firstOrNull { it.state == DownloadState.WAITING }?.entry ?: break
            setState(entry, DownloadState.DOWNLOADING)
            val job = scope.launch { process(entry) }
            current = job
            job.join()
            current = null
            _progress.value = null
            saveQueue()
        }
        val failed = _queue.value.count { it.state == DownloadState.FAILED }
        val ready = _queue.value.count { it.state == DownloadState.READY }
        if (ready + failed > 1) _status.value = "Finished: $ready tables ready" + if (failed > 0) ", $failed failed (select them to try again)." else "."
    }

    private suspend fun process(entry: ArchiveTableEntry) {
        val work = dirFor(entry)
        var keepFiles = false
        try {
            // The table is first downloaded, then copied to its folder
            withContext(Dispatchers.IO) {
                work.mkdirs()
                val needed = 2 * entry.totalSize + 200L * 1024 * 1024 - (work.listFiles()?.sumOf { it.length() } ?: 0L)
                if (work.usableSpace in 1 until needed) throw Exception("not enough free space, ${mb(needed)} are needed")
            }

            val extras = mutableMapOf<String, File>()
            val vpx = File(work, entry.vpxPath.substringAfterLast('/'))
            val meter = SpeedMeter(entry.totalSize)
            _progress.value = DownloadProgress(0, entry.totalSize, 0)

            _status.value = "Downloading ${entry.name}..."
            fun onBytes(received: Long) {
                val progress = meter.update(received)
                _progress.value = progress
                if (progress.bytesPerSecond > 0) _status.value = "Downloading ${entry.name}..." // Also replaces the reason of a retry once it works again
            }
            downloader.download(urlFor(entry.vpxPath), vpx, entry.vpxSize, entry.vpxMd5) { onBytes(it) }

            entry.b2sPath?.let { path ->
                val b2s = File(work, path.substringAfterLast('/'))
                downloader.download(urlFor(path), b2s, entry.b2sSize, entry.b2sMd5) { onBytes(entry.vpxSize + it) }
                extras[b2s.name] = b2s
            }

            // Reading the table script and importing use the pinball engine and storage, so do not disturb a game. Also wait for a while after it,
            // since the application may restart to show the menu again (see VPinballActivity), which must not happen while copying a table.
            while (VPinballManager.isGameActive()) {
                _status.value = "${entry.name} is downloaded, it will be added after the game."
                while (VPinballManager.isGameActive()) delay(1000)
                delay(DELAY_AFTER_GAME_MS)
            }

            _status.value = "Looking for the ROM of ${entry.name}..."
            val romName = withContext(Dispatchers.IO) { findRomName(vpx) }
            var romNote = "no ROM needed"
            if (romName != null) {
                val romPath = roms[romName.lowercase()]
                if (romPath != null) {
                    val rom = File(work, romPath.substringAfterLast('/'))
                    downloader.download(urlFor(romPath), rom, 0)
                    extras["pinmame/roms/${rom.name}"] = rom
                    nvrams[romName.lowercase()]?.let { nvPath ->
                        val nv = File(work, nvPath.substringAfterLast('/'))
                        runCatching { downloader.download(urlFor(nvPath), nv, 0) }.onSuccess { extras["pinmame/nvram/${nv.name}"] = nv }
                        currentCoroutineContext().ensureActive() // runCatching also swallows cancellation
                    }
                    romNote = "ROM $romName"
                } else {
                    romNote = "ROM $romName is not in the collection"
                }
            }

            // Too late to cancel from here: a half-copied table folder would be worse than finishing.
            setState(entry, DownloadState.IMPORTING)
            _status.value = "Adding ${entry.name}..."
            _progress.value = null
            val table = withContext(NonCancellable) { TableManager.getInstance().importDownloadedTable(vpx, extras) }
            if (table == null) throw Exception("the table could not be added")
            setState(entry, DownloadState.READY, romNote)
            _status.value = "${entry.name} is ready ($romNote)."
        } catch (e: Exception) {
            if (e is CancellationException || current?.isActive == false) {
                _queue.update { list -> list.filter { it.entry.name != entry.name } }
                _status.value = "Download of ${entry.name} cancelled."
            } else {
                VPinballManager.log(VPinballLogLevel.ERROR, "Download of ${entry.name} failed: $e")
                setState(entry, DownloadState.FAILED, describe(e))
                _status.value = "Download of ${entry.name} failed: ${describe(e)}"
                keepFiles = true // To continue from there when trying again
            }
        } finally {
            if (!keepFiles) withContext(NonCancellable + Dispatchers.IO) { work.deleteRecursively() }
        }
    }

    private fun setState(entry: ArchiveTableEntry, state: DownloadState, message: String = "") =
        _queue.update { list -> list.map { if (it.entry.name == entry.name) it.copy(state = state, message = message) else it } }

    private fun savedQueue(): List<String> = prefs.getString(PREFS_QUEUE, "").orEmpty().split('\n').filter { it.isNotEmpty() }

    private fun saveQueue() {
        val unfinished = _queue.value.filter { it.state == DownloadState.WAITING || it.state == DownloadState.DOWNLOADING || it.state == DownloadState.IMPORTING }
        prefs.edit().putString(PREFS_QUEUE, unfinished.joinToString("\n") { it.entry.name }).apply()
    }

    private fun dirFor(entry: ArchiveTableEntry) = File(workDir, Integer.toHexString(entry.name.hashCode()))

    /** Average speed over the last seconds. */
    private class SpeedMeter(private val total: Long) {
        private val samples = ArrayDeque<Pair<Long, Long>>()

        @Synchronized
        fun update(received: Long): DownloadProgress {
            val now = System.nanoTime() / 1000000
            samples.addLast(now to received)
            while (samples.size > 2 && now - samples.first().first > 8000) samples.removeFirst()
            val (firstTime, firstBytes) = samples.first()
            val speed = if (now - firstTime >= 1500) (received - firstBytes).coerceAtLeast(0) * 1000 / (now - firstTime) else 0
            return DownloadProgress(received, total, speed)
        }
    }

    private fun fetchIndex(source: TableSource): List<ArchiveTableEntry> {
        val client = OkHttpClient.Builder().followRedirects(true).connectTimeout(20, TimeUnit.SECONDS).readTimeout(60, TimeUnit.SECONDS).build()
        val request = Request.Builder().url(source.indexUrl).build()
        val doc =
            client.newCall(request).execute().use { response ->
                if (!response.isSuccessful) throw Exception("HTTP ${response.code}")
                val body = response.body ?: throw Exception("Empty response")
                DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(body.byteStream())
            }

        data class RemoteFile(val path: String, val size: Long, val md5: String?)
        data class Folder(var vpx: RemoteFile? = null, var b2s: RemoteFile? = null)
        val folders = sortedMapOf<String, Folder>(String.CASE_INSENSITIVE_ORDER)
        roms.clear()
        nvrams.clear()

        val nodes = doc.getElementsByTagName("file")
        for (i in 0 until nodes.length) {
            val el = nodes.item(i) as org.w3c.dom.Element
            val name = el.getAttribute("name")
            val size = el.getElementsByTagName("size").item(0)?.textContent?.trim()?.toLongOrNull() ?: 0L
            val md5 = el.getElementsByTagName("md5").item(0)?.textContent?.trim()
            val parts = name.split('/')
            when {
                parts.size == 2 && parts[0] == "roms" && name.endsWith(".zip", true) -> roms[parts[1].dropLast(4).lowercase()] = name
                parts.size == 2 && parts[0] == "nvram" && name.endsWith(".nv", true) -> nvrams[parts[1].dropLast(3).lowercase()] = name
                parts.size == 3 && parts[0] == "tables" -> {
                    val folder = folders.getOrPut(parts[1]) { Folder() }
                    if (name.endsWith(".vpx", true) && folder.vpx == null) folder.vpx = RemoteFile(name, size, md5)
                    if (name.endsWith(".directb2s", true) && folder.b2s == null) folder.b2s = RemoteFile(name, size, md5)
                }
            }
        }

        return folders.mapNotNull { (name, f) ->
            val vpx = f.vpx ?: return@mapNotNull null
            ArchiveTableEntry(name, vpx.path, vpx.size, vpx.md5, f.b2s?.path, f.b2s?.size ?: 0L, f.b2s?.md5)
        }
    }

    /** Reads the ROM name from the table script (cGameName = "..."). */
    private fun findRomName(vpx: File): String? {
        if (VPinballManager.vpinballJNI.VPinballExtractTableScript(vpx.absolutePath) != VPinballStatus.SUCCESS.value) return null
        val script = File(vpx.parentFile, vpx.nameWithoutExtension + ".vbs")
        if (!script.exists()) return null
        val text = script.readText(Charsets.ISO_8859_1)
        script.delete()
        val patterns =
            listOf(
                Regex("""(?im)^\s*(?:Const\s+|Dim\s+)?cGameName\s*=\s*"([^"]+)""""),
                Regex("""(?im)\.GameName\s*=\s*"([^"]+)""""),
                Regex("""(?im)^\s*(?:Const\s+)?GameName\s*=\s*"([^"]+)""""),
            )
        for (p in patterns) {
            p.findAll(text).map { it.groupValues[1] }.firstOrNull { roms.containsKey(it.lowercase()) }?.let { return it }
        }
        // Fall back to the first quoted string that matches a ROM in the collection.
        Regex(""""([A-Za-z0-9_]{3,16})"""").findAll(text).map { it.groupValues[1] }.firstOrNull { roms.containsKey(it.lowercase()) }?.let { return it }
        return patterns.firstNotNullOfOrNull { p -> p.find(text)?.groupValues?.get(1) }
    }

    private fun urlFor(path: String): String = (_source.value ?: throw Exception("no download link was given")).urlFor(path)

    private fun mb(bytes: Long) = "${(bytes / (1024 * 1024)).coerceAtLeast(1)} MB"

    private fun describe(e: Exception): String =
        when (e) {
            is java.net.UnknownHostException -> "no internet connection"
            is java.net.SocketTimeoutException -> "the server did not answer in time"
            else -> e.message ?: e.javaClass.simpleName
        }
}
