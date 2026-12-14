package com.khumam.gbaduo.achievements

import org.json.JSONArray
import org.json.JSONObject
import java.io.File

data class Achievement(val title: String, val description: String, val points: Int, val unlocked: Boolean, val progress: String)

/**
 * A game's RetroAchievements set as one player has it, in rcheevos' order. rc_client holds it while
 * the game runs; a copy stays in the game's folder ([FILE_NAME]) so Game settings can show it
 * without starting the game.
 *
 * The server also sends warnings dressed up as achievements ([WARNING_ID]). They are never in
 * [items]; [notice] keeps the one about the game itself, e.g. a ROM version with no achievements.
 */
data class AchievementList(val user: String, val items: List<Achievement>, val notice: Notice? = null) {
    data class Notice(val title: String, val description: String)

    val unlocked: Int get() = items.count { it.unlocked }
    val points: Int get() = items.sumOf { it.points }
    val earnedPoints: Int get() = items.sumOf { if (it.unlocked) it.points else 0 }

    /** Written whole and renamed into place, so a reader never sees half a file. */
    fun save(file: File) {
        val json = JSONObject().put(FORMAT_KEY, FORMAT).put(USER, user).put(ACHIEVEMENTS, JSONArray(items.map {
            JSONObject().put("title", it.title).put("description", it.description).put("points", it.points)
                .put("unlocked", it.unlocked).put("progress", it.progress)
        }))
        notice?.let { json.put(NOTICE, JSONObject().put("title", it.title).put("description", it.description)) }
        val temp = File(file.path + ".tmp")
        temp.writeText(json.toString())
        if (!temp.renameTo(file)) temp.delete()
    }

    companion object {
        const val FILE_NAME = "achievements.json"
        private const val USER = "user"
        private const val ACHIEVEMENTS = "achievements"
        private const val NOTICE = "notice"
        private const val FIELDS = 6

        /** Files without it (before 2) had the warnings mixed into the achievements. */
        private const val FORMAT_KEY = "format"
        private const val FORMAT = 2

        /** rcheevos' and RetroAchievements' id for every warning they send as an achievement. */
        const val WARNING_ID = 101_000_001

        /** The server starts the title of every warning about the emulator itself with this. */
        const val EMULATOR_WARNING = "Warning: "

        /** From `RaNative.achievements`: title, description, points, unlocked ("1" or "0"), progress and id for each one. */
        fun fromNative(user: String, fields: Array<String>?): AchievementList? {
            val rows = fields.orEmpty().asList().chunked(FIELDS).filter { it.size == FIELDS }
            if (rows.isEmpty()) return null
            val (warnings, real) = rows.partition { (it[5].toLongOrNull() ?: 0) >= WARNING_ID }
            val items = real.map {
                Achievement(it[0], it[1], it[2].toIntOrNull() ?: 0, unlocked = it[3] == "1", progress = it[4])
            }
            val notice = warnings.firstOrNull { !it[0].startsWith(EMULATOR_WARNING) }?.let { Notice(it[0], it[1]) }
            return AchievementList(user, items, notice)
        }

        /** The saved list, only if it is [user]'s: another player's unlocks are never shown as yours. */
        fun load(file: File, user: String?): AchievementList? = runCatching {
            val json = JSONObject(file.readText())
            require(json.optInt(FORMAT_KEY) == FORMAT)
            val owner = json.getString(USER)
            val array = json.getJSONArray(ACHIEVEMENTS)
            val items = List(array.length()) { index ->
                val item = array.getJSONObject(index)
                Achievement(item.getString("title"), item.getString("description"), item.getInt("points"),
                    item.getBoolean("unlocked"), item.getString("progress"))
            }
            val notice = json.optJSONObject(NOTICE)?.let { Notice(it.getString("title"), it.getString("description")) }
            AchievementList(owner, items, notice).takeIf { owner.equals(user, ignoreCase = true) }
        }.getOrNull()
    }
}
