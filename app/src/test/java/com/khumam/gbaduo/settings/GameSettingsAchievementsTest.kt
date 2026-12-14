package com.khumam.gbaduo.settings

import android.content.Context
import android.content.Intent
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.core.view.children
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.Achievement
import com.khumam.gbaduo.achievements.AchievementList
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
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
import java.io.File

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w640dp-h360dp-land-mdpi")
class GameSettingsAchievementsTest {
    @get:Rule val temp = TemporaryFolder()

    private fun savedList(dir: File) = AchievementList(
        "ash", listOf(Achievement("First Steps", "Beat the first gym", 5, unlocked = true, progress = "")),
    ).save(File(dir, AchievementList.FILE_NAME))

    private fun savedNothing(dir: File, notice: AchievementList.Notice?) =
        AchievementList("ash", emptyList(), notice).save(File(dir, AchievementList.FILE_NAME))

    private fun loggedInAs(name: String) {
        RuntimeEnvironment.getApplication().getSharedPreferences("retroachievements", Context.MODE_PRIVATE)
            .edit().putString("username", name).commit()
    }

    private fun View.views(): Sequence<View> =
        sequenceOf(this) + if (this is ViewGroup) children.flatMap { it.views() } else emptySequence()

    private fun View.textView(text: String) = views().filterIsInstance<TextView>().firstOrNull { it.text.toString() == text }

    private fun onPage(dir: File, check: (GameSettingsActivity, View) -> Unit) {
        val intent = Intent(RuntimeEnvironment.getApplication(), GameSettingsActivity::class.java)
            .putExtra(GameSettingsActivity.EXTRA_GAME_DIR, dir.absolutePath)
            .putExtra(GameSettingsActivity.EXTRA_TITLE, "Test")
        Robolectric.buildActivity(GameSettingsActivity::class.java, intent).use { controller ->
            val activity = controller.setup().get()
            check(activity, activity.window.decorView)
        }
    }

    @Test fun theCardSaysHowFarYouAreAndOpensTheAchievementsPage() {
        val dir = temp.newFolder()
        savedList(dir)
        loggedInAs("ash")

        onPage(dir) { activity, page ->
            val summary = page.textView(activity.getString(R.string.achievements_summary, 1, 1, 5, 5))!!
            (summary.parent.parent as View).performClick()
            shadowOf(Looper.getMainLooper()).idle()

            val next = shadowOf(activity).nextStartedActivity
            assertEquals(AchievementsActivity::class.java.name, next?.component?.className)
            assertEquals(dir.absolutePath, next.getStringExtra(GameSettingsActivity.EXTRA_GAME_DIR))
            assertEquals("Test", next.getStringExtra(GameSettingsActivity.EXTRA_TITLE))
            assertNotNull("in the manifest", activity.packageManager.resolveActivity(next, 0))
            assertNull("a page, not a popup", ShadowDialog.getLatestDialog())
        }
    }

    @Test fun anUnsupportedRomSaysSoOnTheCardWhichStillOpens() {
        val dir = temp.newFolder()
        savedNothing(dir, AchievementList.Notice("Unsupported Game Version", "Not tested."))
        loggedInAs("ash")

        onPage(dir) { _, page ->
            val summary = page.textView("Unsupported Game Version")!!
            assertTrue((summary.parent.parent as View).isEnabled)
        }
    }

    @Test fun aGameWithNoAchievementsSaysSoAndTheCardIsOff() {
        val dir = temp.newFolder()
        savedNothing(dir, notice = null)
        loggedInAs("ash")

        onPage(dir) { activity, page ->
            val summary = page.textView(activity.getString(R.string.ra_no_achievements))!!
            assertFalse((summary.parent.parent as View).isEnabled)
        }
    }

    @Test fun withNothingRecordedForThisPlayerTheCardSaysWhatToDoAndIsOff() {
        val dir = temp.newFolder()
        savedList(dir)
        loggedInAs("gary")

        onPage(dir) { activity, page ->
            val summary = page.textView(activity.getString(R.string.achievements_none))!!
            assertFalse((summary.parent.parent as View).isEnabled)
        }
    }
}
