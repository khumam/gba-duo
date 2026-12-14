package com.khumam.gbaduo.library

import org.json.JSONObject
import java.io.File
import java.io.InputStream
import java.util.zip.CRC32

/**
 * Caches what the library learns about each ROM — its header (title, game code,
 * platform) and CRC32 — keyed by URI and invalidated when size or modified time
 * change, so the library opens a ROM only when it is new or changed. Pure, no Android deps.
 *
 * The parsed file is held in memory and shared by every [RomIndex] on the same file,
 * so lookups never re-read the JSON. Header and "no ROM" puts are buffered until [save].
 */
class RomIndex(private val file: File) {

    /** What [RomEntry.fromHeader] needs from a ROM, without opening it again. */
    data class Header(val title: String, val gameCode: String, val platform: Platform)

    private val path = file.absolutePath

    private fun json(): JSONObject = cache.getOrPut(path) {
        if (file.exists() && file.length() > 0) runCatching { JSONObject(file.readText()) }.getOrDefault(JSONObject()) else JSONObject()
    }

    /** The entry for [key] if the file is unchanged since it was stored. */
    private fun current(key: String, size: Long, lastModified: Long): JSONObject? {
        val entry = json().optJSONObject(key) ?: return null
        if (entry.optLong("size", -1) != size || entry.optLong("modified", -1) != lastModified) return null
        return entry
    }

    /** The entry for [key], kept if the file is unchanged, else a fresh one for its new size and time. */
    private fun entryFor(key: String, size: Long, lastModified: Long): JSONObject =
        current(key, size, lastModified)
            ?: JSONObject().put("size", size).put("modified", lastModified).also { json().put(key, it) }

    fun crc32(key: String, size: Long, lastModified: Long): Long? = synchronized(lock) {
        current(key, size, lastModified)?.optLong("crc32", -1)?.takeIf { it >= 0 }
    }

    fun put(key: String, size: Long, lastModified: Long, crc32: Long) = synchronized(lock) {
        entryFor(key, size, lastModified).put("crc32", crc32)
        write()
    }

    fun header(key: String, size: Long, lastModified: Long): Header? = synchronized(lock) {
        val entry = current(key, size, lastModified) ?: return null
        val platform = Platform.byId(entry.optString("platform", "")) ?: return null
        if (!entry.has("title")) return null
        Header(entry.optString("title"), entry.optString("code"), platform)
    }

    /** Buffered: call [save] after a batch. */
    fun putHeader(key: String, size: Long, lastModified: Long, header: Header) = synchronized(lock) {
        entryFor(key, size, lastModified)
            .put("title", header.title).put("code", header.gameCode).put("platform", header.platform.id)
        dirtyPaths += path
    }

    /** True when the file, unchanged since, was read through and held no ROM: an archive not worth opening again. */
    fun holdsNoRom(key: String, size: Long, lastModified: Long): Boolean = synchronized(lock) {
        current(key, size, lastModified)?.optInt("noRom") == NO_ROM_VERSION
    }

    /** Buffered: call [save] after a batch. */
    fun putNoRom(key: String, size: Long, lastModified: Long) = synchronized(lock) {
        entryFor(key, size, lastModified).put("noRom", NO_ROM_VERSION)
        dirtyPaths += path
    }

    /** Drops entries whose key isn't in [keep] (ROMs deleted or moved, folders removed). Buffered. */
    fun retainOnly(keep: Set<String>) = synchronized(lock) {
        val json = json()
        val stale = json.keys().asSequence().filter { it !in keep }.toList()
        if (stale.isNotEmpty()) {
            stale.forEach(json::remove)
            dirtyPaths += path
        }
    }

    fun save() = synchronized(lock) {
        if (path in dirtyPaths) write()
    }

    private fun write() {
        file.parentFile?.mkdirs()
        file.writeText(json().toString())
        dirtyPaths -= path
    }

    companion object {
        /** Raise when the library learns a new ROM or archive format, so archives set aside before are read again. */
        private const val NO_ROM_VERSION = 1
        private val lock = Any()
        private val cache = HashMap<String, JSONObject>()
        private val dirtyPaths = HashSet<String>()

        fun crc32Of(bytes: ByteArray): Long = CRC32().apply { update(bytes) }.value

        fun crc32Of(input: InputStream): Long {
            val crc = CRC32()
            val buffer = ByteArray(64 * 1024)
            while (true) {
                val n = input.read(buffer)
                if (n < 0) break
                crc.update(buffer, 0, n)
            }
            return crc.value
        }
    }
}
