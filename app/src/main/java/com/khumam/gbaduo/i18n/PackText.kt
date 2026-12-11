package com.khumam.gbaduo.i18n

import android.content.Context
import org.json.JSONObject

/**
 * Translates the fixed texts of companion packs (labels, titles, hints) when the app language has a
 * dictionary in `assets/companion/lang/<code>.json`. A text with no entry is shown as the pack wrote it,
 * so packs that are new or that use their own wording keep working. Texts a pack's script builds at
 * runtime and names that come from the game are not touched.
 */
object PackText {
    @Volatile
    private var words: Map<String, String> = emptyMap()

    /** Loads the dictionary for the language in use. Call at start-up, and again after the language changes. */
    fun configure(context: Context) {
        val code = Language.effectiveCode(context)
        words = if (code == "en") emptyMap() else load(context, code)
    }

    fun translate(text: String): String = words[text] ?: text

    private fun load(context: Context, code: String): Map<String, String> = try {
        val json = context.assets.open("companion/lang/$code.json").bufferedReader().use { JSONObject(it.readText()) }
        buildMap { json.keys().forEach { put(it, json.getString(it)) } }
    } catch (_: Exception) {
        emptyMap()
    }
}
