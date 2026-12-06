package com.khumam.gbaduo.achievements

import android.content.Context
import android.content.SharedPreferences

/**
 * Settings > RetroAchievements > Hardcore mode: off by default. While on, a game started
 * gets no save or load states, no fast-forward, and no pack that can change the game.
 * Cheats are also locked for an already-running game as soon as the setting is enabled.
 */
object HardcoreMode {
    private const val PREFS = "retroachievements"
    private const val KEY_HARDCORE = "hardcore"
    private const val KEY_CHEAT_GENERATION = "cheat_activation_generation"

    data class CheatAccess(val blocked: Boolean, val generation: Long)

    fun enabled(context: Context): Boolean =
        prefs(context).getBoolean(KEY_HARDCORE, false)

    /** Read the flag and activation generation from the same preference snapshot. */
    fun cheatAccess(context: Context): CheatAccess {
        val values = prefs(context).all
        val blocked = values[KEY_HARDCORE] == true
        // Upgrade from builds that had Hardcore but didn't invalidate saved cheat selections.
        val generation = values[KEY_CHEAT_GENERATION] as? Long ?: if (blocked) 1L else 0L
        return CheatAccess(blocked, generation)
    }

    @Synchronized
    fun setEnabled(context: Context, on: Boolean) {
        val previous = cheatAccess(context)
        // Retire all previous activations when Hardcore is turned on, without touching game saves.
        val generation = if (on && !previous.blocked) previous.generation + 1 else previous.generation
        prefs(context).edit().putBoolean(KEY_HARDCORE, on).putLong(KEY_CHEAT_GENERATION, generation).apply()
    }

    fun observe(context: Context, onChange: (Boolean) -> Unit): () -> Unit {
        val prefs = prefs(context)
        val listener = SharedPreferences.OnSharedPreferenceChangeListener { settings, key ->
            if (key == KEY_HARDCORE) onChange(settings.getBoolean(KEY_HARDCORE, false))
        }
        prefs.registerOnSharedPreferenceChangeListener(listener)
        return { prefs.unregisterOnSharedPreferenceChangeListener(listener) }
    }

    private fun prefs(context: Context) = context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
}
