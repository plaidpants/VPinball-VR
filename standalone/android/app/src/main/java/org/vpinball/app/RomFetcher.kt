package org.vpinball.app

import java.io.File
import java.util.concurrent.TimeUnit
import javax.xml.parsers.DocumentBuilderFactory
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import okhttp3.Request
import org.vpinball.app.download.TableSource
import org.vpinball.app.jni.VPinballStatus

/**
 * Looks up and downloads a table's ROM (and NVRAM) from the collection chosen by the user (see TableSource), if any,
 * for tables imported from a file. The collection's ROM/NVRAM index is fetched once and cached.
 */
object RomFetcher {
    private val client =
        OkHttpClient.Builder()
            .followRedirects(true)
            .connectTimeout(20, TimeUnit.SECONDS)
            .readTimeout(60, TimeUnit.SECONDS)
            .build()

    // ROM and NVRAM files in the collection, keyed by lower-case ROM name.
    private val roms = mutableMapOf<String, String>()
    private val nvrams = mutableMapOf<String, String>()
    private val loadMutex = Mutex()
    @Volatile private var loaded: TableSource? = null

    /** Fetch (once) the collection's ROM/NVRAM index. Idempotent and safe to call from any flow. */
    suspend fun loadCollection() {
        val source = TableSource.current ?: throw Exception("no download link was given")
        if (loaded == source) return
        loadMutex.withLock {
            if (loaded == source) return@withLock
            roms.clear()
            nvrams.clear()
            withContext(Dispatchers.IO) {
                val request = Request.Builder().url(source.indexUrl).build()
                client.newCall(request).execute().use { response ->
                    if (!response.isSuccessful) throw Exception("HTTP ${response.code}")
                    val body = response.body ?: throw Exception("Empty response")
                    val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(body.byteStream())
                    val nodes = doc.getElementsByTagName("file")
                    for (i in 0 until nodes.length) {
                        val el = nodes.item(i) as org.w3c.dom.Element
                        val name = el.getAttribute("name")
                        val parts = name.split('/')
                        when {
                            parts.size == 2 && parts[0] == "roms" && name.endsWith(".zip", true) ->
                                roms[parts[1].dropLast(4).lowercase()] = name

                            parts.size == 2 && parts[0] == "nvram" && name.endsWith(".nv", true) ->
                                nvrams[parts[1].dropLast(3).lowercase()] = name
                        }
                    }
                }
            }
            loaded = source
        }
    }

    /**
     * Reads the ROM names the table script declares (cGameName = "...", .GameName = "...", GameName = "..."),
     * in script order, without duplicates. No guessing: a table that names no ROM returns an empty list.
     * Works offline (does not need the collection index).
     */
    fun findRomCandidates(vpx: File): List<String> {
        if (VPinballManager.vpinballJNI.VPinballExtractTableScript(vpx.absolutePath) != VPinballStatus.SUCCESS.value) return emptyList()
        val script = File(vpx.parentFile, vpx.nameWithoutExtension + ".vbs")
        if (!script.exists()) return emptyList()
        val text = script.readText(Charsets.ISO_8859_1)
        script.delete()
        val patterns =
            listOf(
                Regex("""(?im)^\s*(?:Const\s+|Dim\s+|Private\s+|Public\s+)?cGameName\s*=\s*"([^"]+)""""),
                Regex("""(?im)\.GameName\s*=\s*"([^"]+)""""),
                Regex("""(?im)^\s*(?:Const\s+)?GameName\s*=\s*"([^"]+)""""),
            )
        val result = LinkedHashSet<String>()
        for (p in patterns) {
            p.findAll(text).map { it.groupValues[1].trim() }.filter { it.isNotEmpty() }.forEach { result.add(it) }
        }
        return result.toList()
    }

    /** True when the collection index has been loaded and contains [romName]. */
    fun inCollection(romName: String): Boolean = roms.containsKey(romName.lowercase())

    /** Collection path of the ROM (e.g. "roms/indys.zip"), or null when it is not in the collection. */
    fun romPath(romName: String): String? = roms[romName.lowercase()]

    /** Collection path of the NVRAM (e.g. "nvram/indys.nv"), or null when it is not in the collection. */
    fun nvramPath(romName: String): String? = nvrams[romName.lowercase()]

    /** Downloads [path] from the collection into [dest]. Retries up to 3 times on temporary 5xx errors. */
    suspend fun download(path: String, dest: File) {
        var attempt = 1
        while (true) {
            try {
                downloadOnce(path, dest)
                return
            } catch (e: CancellationException) {
                throw e
            } catch (e: ServerBusyException) {
                if (attempt >= 3) throw Exception("HTTP ${e.code} for ${path.substringAfterLast('/')} (the server is busy, try again later)")
                delay(3000L * attempt)
                attempt++
            }
        }
    }

    private class ServerBusyException(val code: Int) : Exception("HTTP $code")

    private suspend fun downloadOnce(path: String, dest: File) =
        withContext(Dispatchers.IO) {
            val request = Request.Builder().url((loaded ?: throw Exception("no download link was given")).urlFor(path)).build()
            ensureActive()
            client.newCall(request).execute().use { response ->
                if (response.code >= 500) throw ServerBusyException(response.code)
                if (!response.isSuccessful) throw Exception("HTTP ${response.code} for ${path.substringAfterLast('/')}")
                val body = response.body ?: throw Exception("Empty response")
                body.byteStream().use { input ->
                    dest.parentFile?.mkdirs()
                    dest.outputStream().use { output ->
                        val buffer = ByteArray(256 * 1024)
                        while (true) {
                            ensureActive()
                            val n = input.read(buffer)
                            if (n < 0) break
                            output.write(buffer, 0, n)
                        }
                    }
                }
            }
        }
}
