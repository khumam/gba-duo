package com.khumam.gbaduo.player

import android.app.Activity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.core.view.children
import com.khumam.gbaduo.R
import com.khumam.gbaduo.companion.CompanionMode
import com.khumam.gbaduo.companion.CompanionPlacement.Target
import com.khumam.gbaduo.companion.PackManifest
import com.khumam.gbaduo.achievements.Achievement
import com.khumam.gbaduo.achievements.AchievementList
import com.khumam.gbaduo.emu.AudioOut
import com.khumam.gbaduo.emu.EmuThread
import com.khumam.gbaduo.emu.GameView
import com.khumam.gbaduo.emu.ShaderChoice
import com.khumam.gbaduo.emu.ShaderPreset
import com.khumam.gbaduo.emu.TiltShift
import com.khumam.gbaduo.controls.ControlPrefs
import com.khumam.gbaduo.emu.InputMapper
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w640dp-h360dp-land-mdpi")
class QuickMenuAchievementsTest {

    private val list = AchievementList(
        "ash",
        listOf(
            Achievement("First Steps", "Beat the first gym", 5, unlocked = true, progress = ""),
            Achievement("Collector", "Catch 50", 10, unlocked = false, progress = "3/50"),
        ),
    )

    private lateinit var activity: Activity
    private lateinit var emu: EmuThread

    private fun menu(achievements: () -> AchievementList?): QuickMenu {
        activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        emu = EmuThread(
            ByteArray(0), activity.filesDir.resolve("game.sav").path, GameView(activity), AudioOut(),
            InputMapper(ControlPrefs.load(activity)), 0,
        )
        return QuickMenu(
            context = activity, emu = emu, states = SaveStates(com.khumam.gbaduo.storage.GameStorage.forGame(
                activity.filesDir, com.khumam.gbaduo.library.Platform.GBA, "Test", "TEST", 1)),
            initialShader = ShaderChoice.Builtin(ShaderPreset.entries.first()), initialTilt = TiltShift.entries.first(),
            initialIntegerScaling = false, hardcore = false,
            onSetFfSpeed = {}, onSetRewindSpeed = {}, onSetShader = {}, onSetTiltShift = {}, onSetIntegerScaling = {}, onQuit = {},
            achievements = achievements,
        ).also { it.show(); idle() }
    }

    private fun idle() = shadowOf(activity.mainLooper).idle()

    private fun View.views(): Sequence<View> =
        sequenceOf(this) + if (this is ViewGroup) children.flatMap { it.views() } else emptySequence()

    private fun dialog() = ShadowDialog.getLatestDialog() as PixelMenuDialog

    private fun texts() = dialog().window!!.decorView.views().filterIsInstance<TextView>().map { it.text.toString() }.toList()

    private fun row(start: String) = dialog().window!!.decorView.views().filterIsInstance<TextView>()
        .firstOrNull { it.text.startsWith(start) }

    @Test fun reconnectingAnInactiveDisplayDisablesPackAndCancelsPendingConsent() {
        menu { null }
        val pack = PackManifest("test", "Test", "1", "Test", 1, listOf("TEST"), emptyList(), 5,
            "layout.json", "main.lua", emptyMap(), gameScriptFile = "game.lua")
        emu.configurePack(pack)
        for (mode in listOf(CompanionMode.OFF, CompanionMode.BLANK_ART)) {
            emu.setCompanionActive(mode.runsPack(Target.Overlay))
            assertEquals(pack, emu.activePack)
            emu.awaitingConsent = true
            emu.setCompanionActive(mode.runsPack(Target.Presentation(1)))
            assertNull(emu.activePack)
            assertFalse(emu.awaitingConsent)
            assertTrue(emu.paused)
            assertFalse(mode.runsPack(Target.Activity(0)))
        }
        emu.setCompanionActive(CompanionMode.ACTIVE.runsPack(Target.Presentation(1)))
        assertEquals(pack, emu.activePack)
    }

    @Test fun retryAppearsAfterSyncFailureAndResumesPlay() {
        val menu = menu { null }
        val label = activity.getString(R.string.sync_retry)
        assertNull(row(label))
        dialog().dismiss()
        idle()
        var retries = 0
        menu.syncFailed = { true }
        menu.retrySync = { retries++ }
        menu.show()
        idle()
        row(label)!!.performClick()
        idle()
        assertEquals(1, retries)
        assertFalse(emu.paused)
    }

    @Test fun theMenuShowsHowManyAreUnlockedAndOpensTheList() {
        menu { list }
        row(activity.getString(R.string.achievements_menu, 1, 2))!!.performClick()
        idle()

        assertTrue(activity.getString(R.string.achievements_summary, 1, 2, 5, 15) in texts())
        assertTrue("✓ First Steps · 5 pts\nBeat the first gym" in texts())
        assertTrue("○ Collector · 10 pts · 3/50\nCatch 50" in texts())
        assertTrue("the game stays paused behind the list", emu.paused)
    }

    @Test fun pressingARowKeepsTheListAndBGoesBackToTheMenu() {
        val quickMenu = menu { list }
        row(activity.getString(R.string.achievements_menu, 1, 2))!!.performClick()
        idle()
        val listDialog = dialog()

        row("✓ First Steps")!!.performClick()
        idle()
        assertTrue(listDialog.isShowing)

        listDialog.dispatchKeyEvent(KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_B))
        idle()

        assertFalse(listDialog.isShowing)
        assertTrue(row(activity.getString(R.string.resume)) != null)
        assertTrue(quickMenu.isShowing)
        assertTrue(emu.paused)
    }

    @Test fun aGameWithNoListHasNoEntry() {
        menu { null }

        assertNull(row("Achievements"))
        assertEquals(activity.getString(R.string.resume), texts().first { it == activity.getString(R.string.resume) })
    }

    @Test fun aRomWithNoAchievementsAddsNoRow() {
        menu { AchievementList("ash", emptyList(), AchievementList.Notice("Unsupported Game Version", "Not tested.")) }

        assertNull(row("Achievements"))
    }
}
