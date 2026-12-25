package org.vpinball.app.download

import android.content.Context
import java.net.URI
import java.net.URLDecoder
import java.net.URLEncoder

/**
 * Where tables are downloaded from. The application does not come with a source: it is a link given by the user.
 *
 * Supported links:
 * - an item of the Internet Archive: https://archive.org/details/<item>, or simply its name
 * - any other list of files, as an https link to an .xml file with the format of the Internet Archive:
 *   <files><file name="tables/My table/My table.vpx"><size>123</size><md5>...</md5></file>...</files>
 *   The names are relative to the folder of the .xml file. Tables are in tables/<name>/ with their backglass (.directb2s), and what they
 *   need in roms/<rom>.zip and nvram/<rom>.nv
 */
data class TableSource(val link: String, val baseUrl: String, val indexUrl: String, val title: String) {
    fun urlFor(path: String): String = baseUrl + "/" + path.split('/').joinToString("/") { encode(it) }

    companion object {
        private const val PREFS = "table_downloads"
        private const val PREFS_SOURCE = "source"
        private lateinit var context: Context

        /** Null until the user gave a link. */
        @Volatile
        var current: TableSource? = null
            private set

        fun initialize(context: Context) {
            this.context = context.applicationContext
            current = parse(this.context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(PREFS_SOURCE, "").orEmpty())
        }

        internal fun set(source: TableSource?) {
            current = source
            context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putString(PREFS_SOURCE, source?.link.orEmpty()).apply()
        }

        /** Returns null if the link is not supported. */
        fun parse(text: String): TableSource? {
            val link = text.trim()
            if (Regex("[A-Za-z0-9][A-Za-z0-9._-]{2,}").matches(link) && !link.endsWith(".xml", true)) return archiveItem(link, link)
            val uri = runCatching { URI(link.replace(" ", "%20")) }.getOrNull() ?: return null
            val host = uri.host?.lowercase() ?: return null
            if (!uri.scheme.equals("https", true)) return null // Android refuses links which are not secure
            val parts = uri.rawPath.orEmpty().split('/').filter { it.isNotEmpty() }
            if (host == "archive.org" || host == "www.archive.org") {
                if (parts.size < 2 || parts[0] !in setOf("details", "download")) return null
                return archiveItem(link, URLDecoder.decode(parts[1], "UTF-8"))
            }
            if (parts.lastOrNull()?.endsWith(".xml", true) != true) return null
            val index = "https://${uri.rawAuthority}${uri.rawPath}"
            return TableSource(link, index.substringBeforeLast('/'), index, host)
        }

        private fun archiveItem(link: String, item: String): TableSource {
            val base = "https://archive.org/download/${encode(item)}"
            return TableSource(link, base, "$base/${encode("${item}_files.xml")}", item.replace('-', ' ').replace('_', ' '))
        }

        private fun encode(text: String) = URLEncoder.encode(text, "UTF-8").replace("+", "%20")
    }
}
