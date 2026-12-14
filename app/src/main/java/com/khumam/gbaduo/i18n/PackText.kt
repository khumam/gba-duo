package com.khumam.gbaduo.i18n

import android.content.Context
import android.content.res.AssetManager
import org.json.JSONObject
import java.util.concurrent.ConcurrentHashMap

/**
 * Translates the fixed texts of companion packs (labels, titles, hints) when the app language has a
 * dictionary in `assets/companion/lang/<code>.json`. A text with no entry is shown as the pack wrote it,
 * so packs that are new or that use their own wording keep working. Texts a pack's script builds at
 * runtime and names that come from the game are not touched.
 *
 * A game can also have a dictionary of its own, `assets/companion/lang/<code>/<pack id>.json`, checked
 * before the shared one. It is for the words the game itself uses (FFVI Advance says "Guil", "Preseas",
 * "Condición"), which are not the right words for other games that share the same English label.
 */
object PackText {
    @Volatile
    private var words: Map<String, String> = emptyMap()
    @Volatile
    private var code: String = "en"
    @Volatile
    private var assets: AssetManager? = null
    private val perPack = ConcurrentHashMap<String, Map<String, String>>()
    private val current = ThreadLocal<String?>()

    /** Loads the dictionary for the language in use. Call at start-up, and again after the language changes. */
    fun configure(context: Context) {
        assets = context.applicationContext.assets
        code = Language.effectiveCode(context)
        perPack.clear()
        words = if (code == "en") emptyMap() else load("companion/lang/$code.json")
    }

    /** Runs [block] (a layout parse) with [packId]'s own dictionary taking priority. */
    fun <T> forPack(packId: String, block: () -> T): T {
        current.set(packId)
        try {
            return block()
        } finally {
            current.remove()
        }
    }

    fun translate(text: String): String {
        val own = current.get()?.let { id -> if (code == "en") null else perPack.getOrPut(id) { load("companion/lang/$code/$id.json") } }
        return own?.get(text) ?: words[text] ?: text
    }

    private fun load(path: String): Map<String, String> = try {
        val json = assets!!.open(path).bufferedReader().use { JSONObject(it.readText()) }
        buildMap { json.keys().forEach { put(it, json.getString(it)) } }
    } catch (_: Exception) {
        emptyMap()
    }
}
