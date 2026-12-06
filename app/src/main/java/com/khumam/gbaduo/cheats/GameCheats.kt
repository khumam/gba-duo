package com.khumam.gbaduo.cheats

import org.json.JSONArray
import org.json.JSONObject
import java.io.File

internal data class ActiveCheat(val source: String, val code: CheatCode)
internal data class CheatListLink(val file: String, val title: String)
internal data class CheatSelection(val list: CheatListLink? = null, val active: List<ActiveCheat> = emptyList())

/** The selected list and its active codes for one ROM, scoped to the current activation generation. */
internal class GameCheats(gameDir: File, private val generation: Long = 0) {
    private val file = File(gameDir, "cheats.json")

    fun selection(): CheatSelection = synchronized(lock) { read() }

    fun active(): List<ActiveCheat> = selection().active

    fun openList(source: String, title: String): CheatSelection = synchronized(lock) {
        require(CheatCatalog.validFile(source))
        val previous = read()
        val next = CheatSelection(CheatListLink(source, title), previous.active.filter { it.source == source })
        if (next != previous) write(next)
        next
    }

    fun select(source: String, codes: List<CheatCode>): List<ActiveCheat> = synchronized(lock) {
        val previous = read()
        require(previous.list?.file == source) { "The selected cheat list has changed" }
        val next = codes.sortedBy { it.index }.map { ActiveCheat(source, it) }
        if (next != previous.active) write(previous.copy(active = next))
        next
    }

    /** Apply the selected list's active codes as one set with shared master-code state. */
    fun groups(): Map<String, List<String>> = active().groupBy(ActiveCheat::source).mapValues { (_, entries) ->
        entries.sortedBy { it.code.index }.flatMap { it.code.lines }
    }

    private fun read(): CheatSelection = runCatching {
        if (!file.isFile) return CheatSelection()
        require(file.length() <= MAX_BYTES)
        val root = JSONObject(file.readText())
        if (root.getInt("version") != 1) return CheatSelection()
        val entries = root.getJSONArray("active")
        require(entries.length() <= MAX_ACTIVE)
        val active = List(entries.length()) { i ->
            val item = entries.getJSONObject(i)
            val lines = item.getJSONArray("lines")
            require(lines.length() in 1..CheatFile.MAX_CODE_LINES)
            ActiveCheat(item.getString("source"), CheatCode(item.getInt("index"), item.getString("name"),
                List(lines.length(), lines::getString)))
        }.also { verifyLimits(it) }
        // Old builds kept a newest-first history, or just the active codes.
        val history = root.optJSONArray("lists") ?: JSONArray()
        val selected = listLink(root.optJSONObject("list"))
            ?: (0 until history.length()).firstNotNullOfOrNull { listLink(history.optJSONObject(it)) }
            ?: active.lastOrNull()?.let { CheatListLink(it.source, it.source.substringBeforeLast('.')) }
        val current = if (root.optLong("activationGeneration", 0) == generation) {
            active.filter { it.source == selected?.file }
        } else emptyList()
        CheatSelection(selected, current)
    }.getOrDefault(CheatSelection())

    private fun listLink(item: JSONObject?): CheatListLink? {
        if (item == null) return null
        val source = item.optString("file").takeIf { CheatCatalog.validFile(it) } ?: return null
        return CheatListLink(source, item.optString("title", source.substringBeforeLast('.')))
    }

    private fun write(state: CheatSelection) {
        verifyLimits(state.active)
        val entries = JSONArray()
        for ((source, code) in state.active) {
            entries.put(JSONObject().put("source", source).put("index", code.index).put("name", code.name)
                .put("lines", JSONArray(code.lines)))
        }
        val root = JSONObject().put("version", 1).put("active", entries).put("activationGeneration", generation)
        state.list?.let { root.put("list", JSONObject().put("file", it.file).put("title", it.title)) }
        val text = root.toString()
        require(text.toByteArray().size <= MAX_BYTES) { "Cheat selection is too large" }
        writeCheatFile(file, text)
    }

    private fun verifyLimits(cheats: List<ActiveCheat>) {
        require(cheats.size <= MAX_ACTIVE && cheats.sumOf { it.code.lines.size } <= MAX_ACTIVE_LINES) { "Too many active cheats" }
        require(cheats.all { (source, code) ->
            CheatCatalog.validFile(source) && code.lines.size in 1..CheatFile.MAX_CODE_LINES &&
                code.lines.all { it.length in 1..17 && it.all { char -> char in "0123456789ABCDEF -:" } }
        }) { "Invalid saved cheat" }
    }

    private companion object {
        val lock = Any()
        const val MAX_ACTIVE = 128
        const val MAX_ACTIVE_LINES = 2048
        const val MAX_BYTES = 256 * 1024
    }
}
