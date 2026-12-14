package com.khumam.gbaduo.companion.ui

import android.content.Intent
import android.os.Looper
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import com.khumam.gbaduo.R
import com.khumam.gbaduo.library.Platform
import com.khumam.gbaduo.storage.GameStorage
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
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
import org.robolectric.shadows.ShadowToast
import java.io.File

/** The second screen's pack list: playing without a pack, the button beside Reload (Y on the controller). */
@RunWith(RobolectricTestRunner::class)
class CompanionShelfNoPackTest {

    private val app = RuntimeEnvironment.getApplication()
    private val storage by lazy { GameStorage.forGame(app.filesDir, Platform.GBA, "Game", "BPRE", 1L) }
    private val noPack get() = app.getString(R.string.no_companion_pack)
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

    private fun CompanionShelfActivity.described(label: String) =
        window.decorView.views().firstOrNull { it.contentDescription == label }

    private val CompanionShelfActivity.noPackButton get() = described(noPack)!!

    private fun CompanionShelfActivity.focused() = window.decorView.findFocus()?.texts().orEmpty()

    private fun CompanionShelfActivity.press(key: Int) {
        dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_DOWN, key))
        dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_UP, key))
    }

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

    private fun open(card: String = "ALPHA"): CompanionShelfActivity {
        controller = Robolectric.buildActivity(CompanionShelfActivity::class.java, gameIntent("Game", 1L)).setup()
        val activity = controller.get()
        await { activity.card(card) != null }
        return activity
    }

    @Test fun noPackIsAButtonBesideReloadAndNotACard() {
        storage.packId = "a"
        val activity = open()

        assertNull(activity.card(noPack.uppercase()))
        val reload = activity.described(app.getString(R.string.shelf_hint_reload))!!
        assertSame(reload.parent, activity.noPackButton.parent)
        assertEquals(View.VISIBLE, activity.noPackButton.visibility)
        assertFalse(activity.noPackButton.isActivated)
    }

    @Test fun theButtonTakesThePackOffTheGame() {
        storage.packId = "a"
        val activity = open()
        assertTrue(inUse in activity.card("ALPHA")!!.texts())

        activity.noPackButton.performClick()

        assertNull(storage.packId)
        assertEquals(app.getString(R.string.shelf_no_pack_hint), ShadowToast.getTextOfLatestToast())
        await { activity.noPackButton.isActivated && inUse !in activity.card("ALPHA")!!.texts() }
        assertTrue("ALPHA" in activity.focused())
    }

    @Test fun yOnTheControllerDoesTheSame() {
        storage.packId = "a"
        val activity = open()

        activity.press(KeyEvent.KEYCODE_BUTTON_Y)

        assertNull(storage.packId)
        await { activity.noPackButton.isActivated }
    }

    @Test fun yDoesNothingWhileTheClockCoversThePacks() {
        storage.packId = "a"
        val activity = open()
        activity.finish() // Back: the clock covers the packs again

        activity.press(KeyEvent.KEYCODE_BUTTON_Y)

        assertEquals("a", storage.packId)
    }

    @Test fun openingAGameWithNoPackShowsTheButtonAsInUse() {
        val activity = open()

        await { activity.noPackButton.isActivated }
        assertTrue("ALPHA" in activity.focused())
    }

    /** The assigned pack was deleted: the cards are the same before and after, the button still has to change. */
    @Test fun aMissingPackCanStillBeTakenOff() {
        storage.packId = "gone"
        val activity = open()
        assertEquals(View.VISIBLE, activity.noPackButton.visibility)
        assertFalse(activity.noPackButton.isActivated)

        activity.noPackButton.performClick()

        assertNull(storage.packId)
        await { activity.noPackButton.isActivated }
    }

    @Test fun theButtonIsHiddenWhenThereIsNoPackToChooseAndNoneAssigned() {
        File(app.filesDir, "packs/a").deleteRecursively()
        val activity = open(app.getString(R.string.shelf_add_pack).uppercase())

        assertNotNull(activity.described(noPack))
        assertEquals(View.GONE, activity.noPackButton.visibility)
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

        activity.noPackButton.performClick()

        assertTrue(waiting.getValue("web:w").isEmpty())
    }
}
