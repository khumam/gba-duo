package com.khumam.gbaduo.i18n

import android.app.LocaleManager
import android.content.Context
import androidx.test.core.app.ApplicationProvider
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.util.Locale

@RunWith(RobolectricTestRunner::class)
class LanguageTest {
    private val context = ApplicationProvider.getApplicationContext<Context>()

    @After
    fun reset() = choose(AppLanguage.SYSTEM)

    private fun choose(language: AppLanguage) {
        Language.set(context, language)
        Language.apply(context)
    }

    @Test
    @Config(sdk = [32])
    fun backToSystemDefaultRestoresTheDeviceLanguage() {
        choose(AppLanguage.SPANISH)
        assertEquals("es", context.resources.configuration.locales[0].language)

        choose(AppLanguage.SYSTEM)

        assertEquals("en", context.resources.configuration.locales[0].language)
        assertEquals("en", Locale.getDefault().language)
        assertEquals("en", Language.effectiveCode(context))
    }

    /** Resources changed by hand are overwritten when the second screen opens; Android 13 can hold the choice itself. */
    @Test
    @Config(sdk = [33])
    fun fromAndroid13TheSystemHoldsTheChoice() {
        val locales = context.getSystemService(LocaleManager::class.java)

        choose(AppLanguage.SPANISH)
        assertEquals("es", locales.applicationLocales.toLanguageTags())
        assertEquals("es", Language.effectiveCode(context))

        choose(AppLanguage.SYSTEM)
        assertEquals("", locales.applicationLocales.toLanguageTags())
        assertEquals("en", Language.effectiveCode(context))
    }
}
