package com.khumam.gbaduo.i18n

import android.app.LocaleManager
import android.content.Context
import android.content.res.Configuration
import android.content.res.Resources
import android.os.Build
import android.os.LocaleList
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
    fun effectiveCode(context: Context): String {
        get(context).tag?.let { return it }
        // Just after going back to System default the app's own resources can still be in the old language.
        val device = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            context.getSystemService(LocaleManager::class.java).systemLocales
        } else {
            context.resources.configuration.locales
        }
        return device[0].language
    }

    /** Once a language has been forced, going back to [AppLanguage.SYSTEM] has to put the device's one back. */
    private var forced = false

    /**
     * Makes the app use the chosen language. From Android 13 the system holds the choice. Before that the resources
     * of [context] (and the app's) are changed by hand: [AppLanguage.SYSTEM] does nothing until another language has
     * been forced in this process; after that it gives back the device's own.
     */
    @Suppress("DEPRECATION")
    fun apply(context: Context) {
        val tag = get(context).tag
        // Resources changed by hand are overwritten by the next configuration change, e.g. the second screen opening.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            val manager = context.getSystemService(LocaleManager::class.java)
            val wanted = if (tag == null) LocaleList.getEmptyLocaleList() else LocaleList(Locale.forLanguageTag(tag))
            if (manager.applicationLocales != wanted) manager.applicationLocales = wanted
            return
        }
        if (tag == null && !forced) return
        if (tag != null) forced = true
        val locales = if (tag != null) LocaleList(Locale.forLanguageTag(tag)) else Resources.getSystem().configuration.locales
        Locale.setDefault(locales[0])
        for (resources in setOf(context.resources, context.applicationContext.resources)) {
            val configuration = Configuration(resources.configuration)
            configuration.setLocales(locales)
            resources.updateConfiguration(configuration, resources.displayMetrics)
        }
    }
}
