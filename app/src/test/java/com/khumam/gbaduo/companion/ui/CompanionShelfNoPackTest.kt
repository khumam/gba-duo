package com.khumam.gbaduo.companion.ui

import android.content.Intent
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import com.khumam.gbaduo.R
import com.khumam.gbaduo.library.Platform
import com.khumam.gbaduo.storage.GameStorage
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ActivityController
import java.io.File

/** The second screen's pack list: playing without a pack, as the library's Companion pack menu allows. */
@RunWith(RobolectricTestRunner::class)
class CompanionShelfNoPackTest {

    private val app = RuntimeEnvironment.getApplication()
    private val storage by lazy { GameStorage.forGame(app.filesDir, Platform.GBA, "Game", "BPRE", 1L) }
    private val noPack get() = app.getString(R.string.no_companion_pack).uppercase()
    private val inUse get() = app.getString(R.string.shelf_active).uppercase()

    @Before
    fun onePackInstalled() {
        val dir = File(app.filesDir, "packs/a").apply { mkdirs() }
        File(dir, "manifest.json").writeText(
            """{"id":"a","name":"Alpha","version":"1.0.0","author":"me","formatVersion":1,
                "match":{"gameCode":["BPRE"],"crc32":[]},"tickHz":4,"layout":"layout.json","values":{}}""",
        )
        // A fresh saved catalog, so the list never goes to the web.
        File(app.cacheDir, "catalog.cache").writeText("${System.currentTimeMillis()}\n{\"formatVersion\":1,\"companions\":[]}")
    }

    private fun View.views(): Sequence<View> = sequence {
        yield(this@views)
        if (this@views is ViewGroup) for (i in 0 until childCount) yieldAll(getChildAt(i).views())
    }

    private fun View.texts() = views().filterIsInstance<TextView>().filter { it.visibility == View.VISIBLE }.map { it.text.toString() }.toList()

    private fun CompanionShelfActivity.card(name: String) =
        window.decorView.views().firstOrNull { it.isClickable && name in it.texts() }

    private fun CompanionShelfActivity.focused() = window.decorView.findFocus()?.texts().orEmpty()

    private fun await(done: () -> Boolean) {
        repeat(500) {
            shadowOf(Looper.getMainLooper()).idle()
            if (done()) return
            Thread.sleep(10)
        }
        fail("Timed out waiting for the pack list")
    }

    private fun gameIntent(title: String, crc: Long) = Intent(app, CompanionShelfActivity::class.java)
        .putExtra(CompanionShelfActivity.EXTRA_PLATFORM_ID, Platform.GBA.id)
        .putExtra(CompanionShelfActivity.EXTRA_TITLE, title)
        .putExtra(CompanionShelfActivity.EXTRA_GAME_CODE, "BPRE")
        .putExtra(CompanionShelfActivity.EXTRA_CRC, crc)
        .putExtra(CompanionShelfActivity.EXTRA_FOCUS, true)

    private lateinit var controller: ActivityController<CompanionShelfActivity>

    private fun open(): CompanionShelfActivity {
        controller = Robolectric.buildActivity(CompanionShelfActivity::class.java, gameIntent("Game", 1L)).setup()
        val activity = controller.get()
        await { activity.card("ALPHA") != null }
        return activity
    }

    @Test fun theNextGameDoesNotOpenWithTheCursorOnNoPack() {
        storage.packId = "a"
        val activity = open()
        activity.card(noPack)!!.requestFocus()
        activity.card(noPack)!!.performClick()
        await { activity.card(noPack)?.texts()?.contains(inUse) == true && noPack in activity.focused() }

        controller.newIntent(gameIntent("Other game", 2L))

        await { "ALPHA" in activity.focused() }
    }

    @Test fun choosingNoPackTakesThePackOffTheGameAndKeepsTheCursorThere() {
        storage.packId = "a"
        val activity = open()
        assertTrue(inUse in activity.card("ALPHA")!!.texts())
        assertFalse(inUse in activity.card(noPack)!!.texts())

        activity.card(noPack)!!.performClick()

        assertNull(storage.packId)
        await { activity.card(noPack)?.texts()?.contains(inUse) == true }
        assertFalse(inUse in activity.card("ALPHA")!!.texts())
        assertTrue(noPack in activity.focused())
    }

    @Test fun openingAGameWithNoPackPutsTheCursorOnAPackAsBefore() {
        val activity = open()
        assertTrue("ALPHA" in activity.focused())
        assertTrue(inUse in activity.card(noPack)!!.texts())
    }

    @Test fun theStatusLineCountsOnlyPacks() {
        val one = app.resources.getQuantityString(R.plurals.shelf_status_packs, 1, 1).uppercase()
        val activity = open()
        assertTrue(activity.window.decorView.texts().any { it.startsWith(one) })
    }

    @Test fun aDownloadStillRunningDoesNotBringAPackBack() {
        val activity = open()
        @Suppress("UNCHECKED_CAST")
        val waiting = CompanionShelfActivity::class.java.getDeclaredField("waiting")
            .apply { isAccessible = true }.get(activity) as MutableMap<String, MutableList<GameStorage>>
        waiting["web:w"] = mutableListOf(storage)

        activity.card(noPack)!!.performClick()

        assertTrue(waiting.getValue("web:w").isEmpty())
    }
}
