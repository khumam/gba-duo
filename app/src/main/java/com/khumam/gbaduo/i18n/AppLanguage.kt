package com.khumam.gbaduo.i18n

import android.content.Context
import android.content.res.Configuration
import java.util.Locale

/** The language the player picked in Settings > Language. [SYSTEM] leaves the device's language alone. */
enum class AppLanguage(val id: String, val tag: String?) {
    SYSTEM("system", null),
    ENGLISH("en", "en"),
    SPANISH("es", "es"),
    ;

    companion object {
        fun byId(id: String?): AppLanguage = entries.firstOrNull { it.id == id } ?: SYSTEM
    }
}

/** App-wide language choice. It covers the app's own screens and the texts of companion packs. */
object Language {
    private const val PREFS = "language"
    private const val KEY = "app_language"

    fun get(context: Context): AppLanguage =
        AppLanguage.byId(context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(KEY, null))

    fun set(context: Context, language: AppLanguage) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putString(KEY, language.id).apply()
    }

    /** The language code in use right now: the choice, or the device's language when it is [AppLanguage.SYSTEM]. */
    fun effectiveCode(context: Context): String =
        get(context).tag ?: context.resources.configuration.locales[0].language

    /** Makes [context]'s resources use the chosen language. Does nothing for [AppLanguage.SYSTEM]. */
    @Suppress("DEPRECATION")
    fun apply(context: Context) {
        val tag = get(context).tag ?: return
        val locale = Locale.forLanguageTag(tag)
        Locale.setDefault(locale)
        val resources = context.resources
        val configuration = Configuration(resources.configuration)
        configuration.setLocale(locale)
        resources.updateConfiguration(configuration, resources.displayMetrics)
    }
}
