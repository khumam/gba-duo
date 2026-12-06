package com.khumam.gbaduo.cheats

import com.khumam.gbaduo.library.Platform
import java.util.Locale

internal data class CheatCode(val index: Int, val name: String, val lines: List<String>)
internal data class CheatList(val codes: List<CheatCode>, val unsupported: Int)

/** RetroArch's .cht format. The source's enable flags are ignored. */
internal object CheatFile {
    private val countField = Regex("""^cheats\s*=\s*(.*)$""")
    private val entryField = Regex("""^cheat(\d+)_(desc|code|handler)\s*=\s*(.*)$""")
    private val hex = Regex("[0-9A-F]+")
    private val gbaRaw = Regex("[0-9A-F]{8}:(?:[0-9A-F]{2}|[0-9A-F]{4}|[0-9A-F]{8})")
    private val gbGameGenie = Regex("[0-9A-F]{3}-[0-9A-F]{3}(?:-[0-9A-F]{3})?")
    private val gbGameGeniePart = Regex("[0-9A-F]{3}")
    private val gbRaw = Regex("[0-9A-F]{4}:[0-9A-F]{2}")
    private val separator = Regex("""[+\s]+""")
    private const val MAX_ENTRIES = 32_768
    internal const val MAX_CODE_LINES = 256

    fun parse(text: String, platform: Platform): CheatList {
        var declared: Int? = null
        val entries = sortedMapOf<Int, Entry>()
        for (line in text.removePrefix("\uFEFF").lineSequence()) {
            val trimmed = line.trim()
            countField.matchEntire(trimmed)?.let {
                val count = value(it.groupValues[1]).toIntOrNull()
                require(count != null && count in 0..MAX_ENTRIES) { "Invalid cheat count" }
                declared = count
            }
            val field = entryField.matchEntire(trimmed) ?: continue
            val index = field.groupValues[1].toIntOrNull()?.takeIf { it in 0 until MAX_ENTRIES } ?: continue
            val entry = entries.getOrPut(index) { Entry() }
            val value = value(field.groupValues[3])
            when (field.groupValues[2]) {
                "desc" -> entry.name = value
                "code" -> entry.code = value
                "handler" -> entry.emulatorHandled = value == "0"
            }
        }
        require(declared != null) { "Missing cheat count" }
        var unsupported = 0
        val codes = entries.mapNotNull { (index, entry) ->
            if (entry.code.isBlank()) return@mapNotNull null
            val lines = if (entry.emulatorHandled) normalize(entry.code, platform) else null
            if (lines == null) {
                unsupported++
                null
            } else {
                CheatCode(index, entry.name.ifBlank { entry.code }.take(512), lines)
            }
        }
        return CheatList(codes, unsupported)
    }

    private class Entry(var name: String = "", var code: String = "", var emulatorHandled: Boolean = true)

    private fun value(raw: String): String = raw.trim().removeSurrounding("\"").replace("\\\"", "\"")

    private fun normalize(raw: String, platform: Platform): List<String>? {
        val tokens = raw.uppercase(Locale.ROOT).split(separator).filter(String::isNotBlank)
        if (tokens.isEmpty() || tokens.size > 2 * MAX_CODE_LINES) return null
        if (platform != Platform.GBA) return gbLines(tokens)

        val lines = mutableListOf<String>()
        var i = 0
        while (i < tokens.size) {
            val first = tokens[i++]
            lines += when {
                gbaRaw.matches(first) -> first
                first.length in setOf(12, 16) && hex.matches(first) -> first.take(8) + " " + first.drop(8)
                first.length == 8 && hex.matches(first) -> {
                    val second = tokens.getOrNull(i++) ?: return null
                    if (second.length !in setOf(4, 8) || !hex.matches(second)) return null
                    "$first $second"
                }
                else -> return null
            }
        }
        return lines.takeIf { it.size <= MAX_CODE_LINES }
    }

    private fun gbLines(tokens: List<String>): List<String>? {
        val lines = mutableListOf<String>()
        var i = 0
        while (i < tokens.size) {
            val first = tokens[i++]
            if (gbGameGeniePart.matches(first)) {
                // Some files replace Game Genie's hyphens with plus signs. A run of more
                // than three groups could have multiple interpretations, so leave it out.
                val parts = mutableListOf(first)
                while (i < tokens.size && gbGameGeniePart.matches(tokens[i])) parts.add(tokens[i++])
                if (parts.size !in 2..3) return null
                lines.add(parts.joinToString("-"))
            } else {
                lines.add(gbLine(first) ?: return null)
            }
        }
        return lines.takeIf { it.size <= MAX_CODE_LINES }
    }

    private fun gbLine(token: String): String? = when {
        token.length == 8 && hex.matches(token) -> token
        gbGameGenie.matches(token) -> token
        gbRaw.matches(token) -> "01${token.substring(5)}${token.substring(2, 4)}${token.take(2)}"
        else -> null
    }
}
