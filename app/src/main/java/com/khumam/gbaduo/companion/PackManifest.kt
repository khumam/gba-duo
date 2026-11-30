package com.khumam.gbaduo.companion

import org.json.JSONArray
import org.json.JSONObject

data class ValueSpec(
    val addr: Long?,
    val ptr: Long?,
    val offset: Int,
    val type: String,
    val mask: Long?,
    val shift: Int,
)

/**
 * One build of the game a pack can read (`match.variants[]`): a region, a revision, or one patched ROM. The app
 * hands the first variant that fits the running ROM to the scripts as `game.variant`, so one pack can carry an
 * address table per build (`pack.require("addr-" .. game.variant)`).
 */
data class PackVariant(
    val id: String,
    val gameCodes: List<String>,
    /** Header software versions (0 = 1.0, 1 = Rev 1); empty = any. */
    val versions: List<Int> = emptyList(),
    /** Whole-ROM CRC32s; empty = any. */
    val crc32s: List<Long> = emptyList(),
) {
    /** Whether a ROM with this code and checksum is one of this variant's (the version is only known in game). */
    fun matches(gameCode: String, crc32: Long): Boolean =
        gameCode in gameCodes && (crc32s.isEmpty() || crc32 in crc32s)

    fun matches(gameCode: String, version: Int, crc32: Long): Boolean =
        matches(gameCode, crc32) && (versions.isEmpty() || version in versions)
}

data class PackManifest(
    val id: String,
    val name: String,
    val version: String,
    val author: String,
    val formatVersion: Int,
    val gameCodes: List<String>,
    val crc32s: List<Long>,
    val tickHz: Int,
    val layoutFile: String,
    val scriptFile: String?,
    val values: Map<String, ValueSpec>,
    /** CSS files (relative to the pack root), applied in order after the app's built-in styles. */
    val styleFiles: List<String> = emptyList(),
    /** What the pack may do beyond reading the game: see [PERMISSIONS]. */
    val permissions: Set<String> = emptySet(),
    /** The pack's game.lua (relative to the pack root), run against the game itself every frame; see [GameScriptAccess]. */
    val gameScriptFile: String? = null,
    /** `match.variants`, in the manifest's order (the first that fits wins); see [PackVariant]. */
    val variants: List<PackVariant> = emptyList(),
    /** The screen the pack was drawn for and how it fits another one (`screen`, optional); see [PackScreen]. */
    val screen: PackScreen = PackScreen.DEFAULT,
) {
    /** The pack's actions may change the game's RAM (`mem.write*`), once the player allows it. */
    val canWriteMemory: Boolean get() = MEMORY_WRITE in permissions

    /** Every game code the pack is made for: the top-level `gameCode` list and each variant's. */
    val allGameCodes: List<String> get() = (gameCodes + variants.flatMap { it.gameCodes }).distinct()

    /**
     * The top-level `gameCode`/`crc32` lists (crc32 ignored when the pack declares none) or any variant. A variant's
     * `version` isn't checked here (the library only knows code and checksum); [variantFor] picks one in game.
     */
    fun matches(gameCode: String, crc32: Long): Boolean =
        (gameCode in gameCodes && (crc32s.isEmpty() || crc32 in crc32s)) || variants.any { it.matches(gameCode, crc32) }

    /** The first variant made for this exact ROM, or null (no variants, or the pack was assigned to another build). */
    fun variantFor(gameCode: String, version: Int, crc32: Long): PackVariant? =
        variants.firstOrNull { it.matches(gameCode, version, crc32) }

    /**
     * Same game, another region or revision (GBA codes share their first three letters), for a pack that doesn't pin
     * ROM checksums: a checksum belongs to one ROM, so codes listed only with CRCs are never offered to another region.
     */
    fun matchesOtherRegion(gameCode: String): Boolean {
        if (gameCode in allGameCodes) return false
        val unpinned = (if (crc32s.isEmpty()) gameCodes else emptyList()) +
            variants.filter { it.crc32s.isEmpty() }.flatMap { it.gameCodes }
        return unpinned.any { sameGame(it, gameCode) }
    }

    class InvalidManifestException(message: String) : Exception(message)

    companion object {
        /** 1: original format. 2: adds `styles` (CSS). 3: adds `permissions`. 4: adds `gameScript`. 5: adds `match.variants`. */
        const val SUPPORTED_FORMAT_VERSION = 5
        private const val STYLES_FORMAT_VERSION = 2
        private const val PERMISSIONS_FORMAT_VERSION = 3
        private const val GAME_SCRIPT_FORMAT_VERSION = 4
        private const val VARIANTS_FORMAT_VERSION = 5
        private const val MAX_VARIANTS = 64

        const val MEMORY_WRITE = "memory-write"

        /** GB/GBC codes (`DMG-`/`CGB-`) carry no game identity, so they never count as the same game. */
        fun sameGame(a: String, b: String): Boolean {
            val x = a.trim().uppercase()
            val y = b.trim().uppercase()
            return x.length == 4 && y.length == 4 && '-' !in x && '-' !in y && x.take(3) == y.take(3)
        }

        /** Every permission a manifest may ask for. Anything else is refused, so a typo can't pass silently. */
        val PERMISSIONS = setOf(MEMORY_WRITE)
        private val ID_REGEX = Regex("^[a-z0-9-]{1,64}$")

        fun isValidId(id: String): Boolean = ID_REGEX.matches(id)

        private fun hex(s: String): Long = s.removePrefix("0x").removePrefix("0X").toLong(16)

        fun parse(json: String): PackManifest {
            val root = try {
                JSONObject(json)
            } catch (e: Exception) {
                throw InvalidManifestException("Malformed JSON: ${e.message}")
            }

            val formatVersion = root.optInt("formatVersion", -1)
            if (formatVersion !in 1..SUPPORTED_FORMAT_VERSION) {
                throw InvalidManifestException("Unsupported formatVersion $formatVersion")
            }

            val id = root.optString("id", "")
            val match = root.optJSONObject("match") ?: throw InvalidManifestException("Missing 'match'")
            val gameCodes = match.optJSONArray("gameCode")?.let { arr ->
                (0 until arr.length()).map { arr.getString(it) }
            } ?: emptyList()
            val crc32s = match.optJSONArray("crc32")?.let { arr ->
                (0 until arr.length()).map { hex(arr.getString(it)) }
            } ?: emptyList()
            val variants = parseVariants(match, formatVersion)

            val valuesJson = root.optJSONObject("values") ?: JSONObject()
            val values = valuesJson.keys().asSequence().associateWith { key ->
                val v = valuesJson.getJSONObject(key)
                ValueSpec(
                    addr = if (v.has("addr")) hex(v.getString("addr")) else null,
                    ptr = if (v.has("ptr")) hex(v.getString("ptr")) else null,
                    offset = v.optInt("offset", 0),
                    type = v.getString("type"),
                    mask = if (v.has("mask")) hex(v.getString("mask")) else null,
                    shift = v.optInt("shift", 0),
                )
            }

            val styleFiles = root.optJSONArray("styles")?.let { arr -> (0 until arr.length()).map { arr.getString(it) } } ?: emptyList()
            if (styleFiles.isNotEmpty() && formatVersion < STYLES_FORMAT_VERSION) {
                throw InvalidManifestException("'styles' needs formatVersion $STYLES_FORMAT_VERSION")
            }

            val permissionsJson = root.optJSONArray("permissions")
            val permissions = permissionsJson?.let { arr -> (0 until arr.length()).map { arr.getString(it) }.toSet() } ?: emptySet()
            if (permissionsJson != null && formatVersion < PERMISSIONS_FORMAT_VERSION) {
                throw InvalidManifestException("'permissions' needs formatVersion $PERMISSIONS_FORMAT_VERSION")
            }
            val gameScriptFile = root.optString("gameScript", "").ifBlank { null }
            if (gameScriptFile != null && formatVersion < GAME_SCRIPT_FORMAT_VERSION) {
                throw InvalidManifestException("'gameScript' needs formatVersion $GAME_SCRIPT_FORMAT_VERSION")
            }
            val unknown = permissions - PERMISSIONS
            if (unknown.isNotEmpty()) {
                throw InvalidManifestException("Unknown permission ${unknown.joinToString()}")
            }

            return PackManifest(
                id = id,
                name = root.optString("name", id),
                version = root.optString("version", "0.0.0"),
                author = root.optString("author", ""),
                formatVersion = formatVersion,
                gameCodes = gameCodes,
                crc32s = crc32s,
                tickHz = root.optInt("tickHz", 4).coerceIn(1, 30),
                layoutFile = root.optString("layout", "layout.json"),
                scriptFile = root.optString("script", "").ifBlank { null },
                values = values,
                styleFiles = styleFiles,
                permissions = permissions,
                gameScriptFile = gameScriptFile,
                variants = variants,
                screen = PackScreen.parse(root.optJSONObject("screen")),
            )
        }

        /** A string or a list of strings, as `gameCode` may be written either way inside a variant. */
        private fun stringOrList(obj: JSONObject, key: String): List<String> = when (val v = obj.opt(key)) {
            null, JSONObject.NULL -> emptyList()
            is JSONArray -> (0 until v.length()).map { v.getString(it) }
            else -> listOf(v.toString())
        }

        private fun parseVariants(match: JSONObject, formatVersion: Int): List<PackVariant> {
            val arr = match.optJSONArray("variants") ?: return emptyList()
            if (formatVersion < VARIANTS_FORMAT_VERSION) {
                throw InvalidManifestException("'variants' needs formatVersion $VARIANTS_FORMAT_VERSION")
            }
            if (arr.length() > MAX_VARIANTS) throw InvalidManifestException("At most $MAX_VARIANTS variants")
            val seen = mutableSetOf<String>()
            return (0 until arr.length()).map { i ->
                val v = arr.optJSONObject(i) ?: throw InvalidManifestException("Variant $i is not an object")
                val id = v.optString("id", "")
                if (!isValidId(id)) throw InvalidManifestException("Variant $i needs an 'id' of a-z, 0-9 and '-'")
                if (!seen.add(id)) throw InvalidManifestException("Variant id '$id' is used twice")
                val codes = stringOrList(v, "gameCode")
                if (codes.isEmpty()) throw InvalidManifestException("Variant '$id' needs a 'gameCode'")
                val versions = when (val ver = v.opt("version")) {
                    null, JSONObject.NULL -> emptyList()
                    is JSONArray -> (0 until ver.length()).map { ver.getInt(it) }
                    is Number -> listOf(ver.toInt())
                    else -> throw InvalidManifestException("Variant '$id': 'version' must be a number or a list of numbers")
                }
                if (versions.any { it !in 0..255 }) throw InvalidManifestException("Variant '$id': 'version' is 0 to 255")
                val crcs = stringOrList(v, "crc32").map {
                    runCatching { hex(it) }.getOrElse { _ -> throw InvalidManifestException("Variant '$id': bad crc32 '$it'") }
                }
                PackVariant(id, codes, versions, crcs)
            }
        }
    }
}
