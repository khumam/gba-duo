package com.khumam.gbaduo.cheats

import com.khumam.gbaduo.library.Platform
import com.khumam.gbaduo.library.artwork.Http
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.net.URLEncoder
import java.nio.file.Files
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardCopyOption.REPLACE_EXISTING
import java.security.MessageDigest
import java.util.Locale

internal data class CheatCatalogEntry(val file: String, val title: String, val romName: String, val format: String?, val crc32s: Set<String>) {
    val displayName: String get() = if (format.isNullOrBlank()) romName else "$romName · $format"
    fun matches(crc32: String) = crc32 in crc32s
}

/** The hosted v1 index and one downloaded file at a time. The cache works without a network connection. */
internal class CheatCatalog(private val http: Http, private val dir: File, private val now: () -> Long = System::currentTimeMillis) {
    fun index(platform: Platform): List<CheatCatalogEntry> = cached(platform, "index.json", "index.json") { parseIndex(it, platform) }

    fun codes(platform: Platform, file: String): CheatList {
        require(validFile(file)) { "Invalid cheat filename" }
        // Long names, Unicode and case-colliding names shouldn't become local filesystem paths.
        val key = MessageDigest.getInstance("SHA-256").digest(file.toByteArray()).joinToString("") { "%02x".format(it) }
        return cached(platform, file, "$key.cht") { CheatFile.parse(it, platform) }
    }

    private fun <T> cached(platform: Platform, remote: String, local: String, parse: (String) -> T): T {
        val file = File(File(dir, platform.id), local)
        val previous = runCatching {
            if (file.isFile && file.length() in 1..MAX_DOWNLOAD.toLong()) parse(file.readText()) else null
        }.getOrNull()
        if (previous != null && now() - file.lastModified() in 0 until MAX_AGE) return previous
        return try {
            val segment = URLEncoder.encode(remote, Charsets.UTF_8.name()).replace("+", "%20")
            val response = http.get("$ROOT/${platform.id}/$segment", emptyMap())
            if (response.code != 200) throw IOException("HTTP ${response.code}")
            require(response.body.size in 1..MAX_DOWNLOAD) { "Invalid cheat download size" }
            val text = response.body.toString(Charsets.UTF_8)
            parse(text).also { runCatching { writeCheatFile(file, text) } }
        } catch (error: Exception) {
            previous ?: throw error
        }
    }

    companion object {
        private const val ROOT = "https://raw.githubusercontent.com/khumam/gba-duo-cheats/main"
        private const val MAX_DOWNLOAD = 2 * 1024 * 1024
        private const val MAX_AGE = 24 * 60 * 60 * 1000L
        private val crc = Regex("[A-F0-9]{8}")

        fun parseIndex(text: String, platform: Platform): List<CheatCatalogEntry> {
            val root = JSONObject(text.removePrefix("\uFEFF"))
            require(root.optInt("schemaVersion") == 1 && root.optString("platform") == platform.id) { "Unsupported cheat index" }
            val entries = root.getJSONArray("entries")
            require(entries.length() <= 10_000) { "Cheat index is too large" }
            return List(entries.length()) { i ->
                val entry = entries.getJSONObject(i)
                val file = entry.getString("file")
                require(validFile(file)) { "Invalid cheat filename" }
                val title = entry.getString("title")
                val checksums = entry.optJSONArray("crc32s") ?: JSONArray()
                CheatCatalogEntry(file, title, entry.optString("romName", title), entry.optString("format").ifBlank { null },
                    List(checksums.length()) { checksums.optString(it).uppercase(Locale.ROOT) }.filter(crc::matches).toSet())
            }.distinctBy(CheatCatalogEntry::file)
        }

        fun crcTag(crc32: Long): String = "%08X".format(Locale.ROOT, crc32 and 0xffffffffL)

        internal fun validFile(file: String): Boolean = file.length in 5..255 && file.endsWith(".cht", ignoreCase = true) &&
            file.none { it == '/' || it == '\\' || it.isISOControl() }
    }
}

/** Write beside the target so readers see either the previous complete file or the new one. */
internal fun writeCheatFile(file: File, text: String) {
    val parent = file.parentFile ?: throw IOException("No directory for cheat file")
    parent.mkdirs()
    val temp = File.createTempFile("cheats-", ".tmp", parent)
    try {
        temp.writeText(text)
        Files.move(temp.toPath(), file.toPath(), ATOMIC_MOVE, REPLACE_EXISTING)
    } finally {
        temp.delete()
    }
}
