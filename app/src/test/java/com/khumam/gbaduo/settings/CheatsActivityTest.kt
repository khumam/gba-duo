package com.khumam.gbaduo.settings

import android.content.Intent
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.ListView
import android.widget.TextView
import androidx.core.view.children
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.HardcoreMode
import com.khumam.gbaduo.cheats.GameCheats
import com.khumam.gbaduo.player.PixelMenuDialog
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog
import org.robolectric.shadows.ShadowToast
import java.io.File
import java.security.MessageDigest

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w640dp-h360dp-land-mdpi")
class CheatsActivityTest {
    @get:Rule val temp = TemporaryFolder()

    @Test fun returningFromAConfigurationLeavesAListCardAndKeepsTheDraft() {
        val gameDir = temp.newFolder()
        val app = RuntimeEnvironment.getApplication()
        val cache = File(app.cacheDir, "cheats/gba").apply { mkdirs() }
        val filename = "Test (USA).cht"
        val other = "Other (USA).cht"
        File(cache, "index.json").writeText("""{"platform":"gba","schemaVersion":1,"entries":[
            {"file":"$filename","title":"Test","romName":"Test (USA)","crc32s":["01234567"]},
            {"file":"$other","title":"Other","romName":"Other (USA)"}]}
        """.trimIndent())
        for (file in listOf(filename, other)) {
            val key = MessageDigest.getInstance("SHA-256").digest(file.toByteArray()).joinToString("") { "%02x".format(it) }
            File(cache, "$key.cht").writeText("cheats = 1\ncheat0_desc = \"Example code\"\ncheat0_code = \"02000000+0001\"\n")
        }
        val intent = Intent(app, CheatsActivity::class.java)
            .putExtra(GameSettingsActivity.EXTRA_GAME_DIR, gameDir.absolutePath)
            .putExtra(GameSettingsActivity.EXTRA_PLATFORM_ID, "gba")
            .putExtra(GameSettingsActivity.EXTRA_TITLE, "Test")
            .putExtra(GameSettingsActivity.EXTRA_CRC, 0x01234567L)

        Robolectric.buildActivity(CheatsActivity::class.java, intent).use { controller ->
            val activity = controller.setup().get()
            clickText(activity.window.decorView, activity.getString(R.string.cheats_browse).uppercase())
            await { ShadowDialog.getLatestDialog() is PixelMenuDialog }
            val picker = ShadowDialog.getLatestDialog() as PixelMenuDialog
            val catalog = picker.window!!.decorView.views().filterIsInstance<ListView>().single()
            assertTrue(catalog.performItemClick(null, 0, 0))

            fun checklist() = activity.window.decorView.views().filterIsInstance<ListView>().firstOrNull()
            await { checklist() != null }
            assertFalse(picker.isShowing)
            val list = checkNotNull(checklist())
            assertEquals(1, list.adapter.count)
            assertTrue(list.performItemClick(null, 0, 0))

            clickText(activity.window.decorView, activity.getString(R.string.back))
            assertTrue(checklist() == null)
            assertTrue(GameCheats(gameDir).active().isEmpty())
            assertEquals(filename, GameCheats(gameDir).selection().list?.file)
            clickText(activity.window.decorView, "TEST (USA)")
            await { checklist() != null }
            val reopened = checkNotNull(checklist())
            assertTrue(reopened.isItemChecked(0))
            assertFalse(picker.isShowing)

            val save = activity.window.decorView.views().filterIsInstance<TextView>()
                .single { it.text.toString() == activity.getString(R.string.cheats_save) }
            assertTrue(save.isEnabled)
            assertTrue(save.performClick())
            await { ShadowToast.getTextOfLatestToast() == activity.getString(R.string.cheats_saved) }
            assertEquals("Example code", GameCheats(gameDir).active().single().code.name)
            assertTrue(checklist() === reopened)

            clickText(activity.window.decorView, activity.getString(R.string.back))
            assertTrue(checklist() == null)
            assertFalse(activity.window.decorView.views().filterIsInstance<TextView>().any { it.text == "EXAMPLE CODE" })
            clickText(activity.window.decorView, activity.getString(R.string.cheats_browse).uppercase())
            await { ShadowDialog.getLatestDialog() is PixelMenuDialog && ShadowDialog.getLatestDialog().isShowing }
            val secondPicker = ShadowDialog.getLatestDialog() as PixelMenuDialog
            val choices = secondPicker.window!!.decorView.views().filterIsInstance<ListView>().single()
            assertTrue(choices.performItemClick(null, 1, 1))
            await { checklist() != null }
            assertFalse(checkNotNull(checklist()).isItemChecked(0))
            clickText(activity.window.decorView, activity.getString(R.string.back))
            assertEquals(other, GameCheats(gameDir).selection().list?.file)
            assertTrue(GameCheats(gameDir).active().isEmpty())
            assertEquals(1, activity.window.decorView.views().filterIsInstance<TextView>()
                .count { it.text == activity.getString(R.string.cheats_configure) })
            clickText(activity.window.decorView, "OTHER (USA)")
            await { checklist() != null }
            HardcoreMode.setEnabled(activity, true)
            shadowOf(Looper.getMainLooper()).idle()
            assertTrue(activity.isFinishing)
            assertEquals(other, GameCheats(gameDir).selection().list?.file)
        }
    }

    @Test fun hardcoreBlocksDirectAccessToCheats() {
        val app = RuntimeEnvironment.getApplication()
        HardcoreMode.setEnabled(app, true)
        val intent = Intent(app, CheatsActivity::class.java)
            .putExtra(GameSettingsActivity.EXTRA_GAME_DIR, temp.newFolder().absolutePath)
            .putExtra(GameSettingsActivity.EXTRA_PLATFORM_ID, "gba")
        Robolectric.buildActivity(CheatsActivity::class.java, intent).use { controller ->
            assertTrue(controller.setup().get().isFinishing)
            assertEquals(app.getString(R.string.cheats_hardcore), ShadowToast.getTextOfLatestToast())
        }
    }

    private fun clickText(root: View, text: String) {
        val label = root.views().filterIsInstance<TextView>().single { it.text.toString() == text }
        assertTrue(generateSequence(label as View) { it.parent as? View }.first { it.isClickable }.performClick())
    }

    private fun View.views(): Sequence<View> = sequence {
        yield(this@views)
        if (this@views is ViewGroup) for (child in this@views.children) yieldAll(child.views())
    }

    private fun await(ready: () -> Boolean) {
        val deadline = System.nanoTime() + 5_000_000_000L
        while (System.nanoTime() < deadline) {
            shadowOf(Looper.getMainLooper()).idle()
            if (ready()) return
            Thread.sleep(10)
        }
        assertTrue("Cheats UI did not reach the expected state", ready())
    }
}
