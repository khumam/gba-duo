package com.khumam.gbaduo.achievements

import android.content.Context
import android.content.SharedPreferences
import com.khumam.gbaduo.BuildConfig
import com.khumam.gbaduo.companion.PackManifest

/**
 * Settings > RetroAchievements > Hardcore mode: off by default. While on, a game started
 * gets no save or load states, no fast-forward, and no pack that can change the game
 * (such a pack isn't loaded at all). Cheats are also locked for an already-running game
 * as soon as the setting is enabled.
 *
 * These rules apply whether or not RetroAchievements has approved GBADuo yet; until then
 * the unlocks themselves stay softcore (see [unlocksAsHardcore]).
 */
object HardcoreMode {
    private const val PREFS = "retroachievements"
    private const val KEY_HARDCORE = "hardcore"
    private const val KEY_CHEAT_GENERATION = "cheat_activation_generation"

    data class CheatAccess(val blocked: Boolean, val generation: Long)

    /** A pack that may write to the game isn't used in hardcore: not its writes, its screen or its game.lua. */
    fun blocks(pack: PackManifest, hardcore: Boolean): Boolean = hardcore && pack.canWriteMemory

    /**
     * Whether this game's unlocks are sent as hardcore. RetroAchievements demotes them from a client it hasn't
     * approved, and rcheevos would then show them as locked again on the next start, so RA_HARDCORE_APPROVED
     * (app/build.gradle.kts) stays false until it has. The build sent to RA for review needs it true.
     */
    fun unlocksAsHardcore(hardcore: Boolean, approved: Boolean = BuildConfig.RA_HARDCORE_APPROVED): Boolean =
        hardcore && approved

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
