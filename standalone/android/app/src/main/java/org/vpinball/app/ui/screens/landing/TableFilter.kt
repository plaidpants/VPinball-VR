package org.vpinball.app.ui.screens.landing

import java.text.Normalizer

/** Quick filters. Selected ones of the same group add up ("Bally" or "Williams"), different groups narrow the list ("Bally" and "VR"). */
enum class TableTag(val label: String, val group: Int, private val matcher: (String) -> Boolean) {
    VR("VR", 0, { Regex("""(^| )vr( |room|[0-9]|$)""").containsMatchIn(it) }),
    BALLY("Bally", 1, { " bally" in " $it" }),
    WILLIAMS("Williams", 1, { "williams" in it }),
    STERN("Stern", 1, { Regex("""(^| )stern""").containsMatchIn(it) }),
    GOTTLIEB("Gottlieb", 1, { "gottlieb" in it || "premier" in it }),
    DATA_EAST("Data East", 1, { "data east" in it || "dataeast" in it }),
    SEGA("Sega", 1, { Regex("""(^| )sega( |[0-9]|$)""").containsMatchIn(it) }),
    CAPCOM("Capcom", 1, { "capcom" in it }),
    ZACCARIA("Zaccaria", 1, { "zaccaria" in it }),
    CHICAGO_COIN("Chicago Coin", 1, { "chicago coin" in it }),
    JERSEY_JACK("Jersey Jack", 1, { "jersey jack" in it || Regex("""(^| )jjp( |[0-9]|$)""").containsMatchIn(it) }),
    ORIGINAL("Original", 1, { Regex("""(^| )original ((19|20)[0-9][0-9]|[a-z]+ (19|20)[0-9][0-9])""").containsMatchIn(it) }),
    BEFORE_1970("Before 1970", 2, { yearOf(it) in 1900..1969 }),
    YEARS_1970("1970s", 2, { yearOf(it) in 1970..1979 }),
    YEARS_1980("1980s", 2, { yearOf(it) in 1980..1989 }),
    YEARS_1990("1990s", 2, { yearOf(it) in 1990..1999 }),
    SINCE_2000("2000 and later", 2, { yearOf(it) in 2000..2099 });

    /** [text] is a table name prepared by [TableFilter.normalize]. */
    fun matches(text: String) = matcher(text)
}

/** Year of the machine: tables are usually named "Name (Manufacturer 1980) Author Version". */
private fun yearOf(text: String): Int = Regex("""(^|[^0-9])((19[3-9]|20[0-4])[0-9])(?![0-9])""").findAll(text).map { it.groupValues[2].toInt() }.lastOrNull() ?: 0

data class TableFilter(val query: String = "", val tags: Set<TableTag> = emptySet()) {
    val isActive: Boolean
        get() = query.isNotBlank() || tags.isNotEmpty()

    fun toggle(tag: TableTag) = copy(tags = if (tag in tags) tags - tag else tags + tag)

    /** Every word must be somewhere in the name, in any order. */
    fun matches(normalizedName: String): Boolean {
        val words = normalize(query).split(' ').filter { it.isNotEmpty() }
        return words.all { it in normalizedName } && tags.groupBy { it.group }.values.all { group -> group.any { it.matches(normalizedName) } }
    }

    fun <T> apply(items: List<T>, nameOf: (T) -> String): List<T> = if (isActive) items.filter { matches(normalize(nameOf(it))) } else items

    companion object {
        /** Lower case, without accents, any punctuation being a single space. */
        fun normalize(name: String): String =
            Normalizer.normalize(name, Normalizer.Form.NFD)
                .lowercase()
                .replace(Regex("""\p{Mn}+"""), "")
                .replace("'", "")
                .replace(Regex("""[^\p{L}\p{N}]+"""), " ")
                .trim()

        /** The filters which are useful for these names, with the number of matching ones. */
        fun availableTags(names: List<String>): List<Pair<TableTag, Int>> {
            val normalized = names.map { normalize(it) }
            return TableTag.entries.map { tag -> tag to normalized.count { tag.matches(it) } }.filter { it.second > 0 }
        }
    }
}
