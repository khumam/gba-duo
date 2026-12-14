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

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w640dp-h360dp-land-mdpi")
class AchievementsActivityTest {
    @get:Rule val temp = TemporaryFolder()

    private val collector = Achievement("Collector", "Catch 50", 10, unlocked = false, progress = "3/50")
    private val firstSteps = Achievement("First Steps", "Beat the first gym", 5, unlocked = true, progress = "")

    private fun View.views(): Sequence<View> =
        sequenceOf(this) + if (this is ViewGroup) children.flatMap { it.views() } else emptySequence()

    private fun View.texts() = views().filterIsInstance<TextView>().map { it.text.toString() }.toList()

    private fun onPage(
        items: List<Achievement>, player: String = "ash", notice: AchievementList.Notice? = null, check: (AchievementsActivity) -> Unit,
    ) {
        val app = RuntimeEnvironment.getApplication()
        val dir = temp.newFolder()
        AchievementList("ash", items, notice).save(java.io.File(dir, AchievementList.FILE_NAME))
        app.getSharedPreferences("retroachievements", Context.MODE_PRIVATE).edit().putString("username", player).commit()
        val intent = Intent(app, AchievementsActivity::class.java)
            .putExtra(GameSettingsActivity.EXTRA_GAME_DIR, dir.absolutePath)
            .putExtra(GameSettingsActivity.EXTRA_TITLE, "Test")
            .putExtra(GameSettingsActivity.EXTRA_PLATFORM, "GBA")
        Robolectric.buildActivity(AchievementsActivity::class.java, intent).use { controller ->
            val activity = controller.setup().get()
            shadowOf(Looper.getMainLooper()).idle()
            check(activity)
        }
    }

    @Test fun listsWhatIsUnlockedThenWhatIsLeft() = onPage(listOf(collector, firstSteps)) { activity ->
        val texts = activity.window.decorView.texts()

        assertTrue("counts", texts.any { it.contains("1/2") && it.contains("5/15") })
        val order = listOf(
            activity.getString(R.string.achievements_unlocked).uppercase(), "First Steps",
            activity.getString(R.string.achievements_locked).uppercase(), "Collector",
        ).map { texts.indexOf(it) }
        assertTrue("all there: $texts", order.none { it < 0 })
        assertEquals(order.sorted(), order)
        assertTrue(texts.containsAll(listOf("Beat the first gym", "Catch 50", "5 pts", "10 pts", "3/50")))
    }

    @Test fun aSectionWithNothingInItIsLeftOut() = onPage(listOf(collector)) { activity ->
        val texts = activity.window.decorView.texts()

        assertFalse(activity.getString(R.string.achievements_unlocked).uppercase() in texts)
        assertTrue(activity.getString(R.string.achievements_locked).uppercase() in texts)
    }

    @Test fun anUnsupportedRomIsExplainedInsteadOfListed() =
        onPage(emptyList(), notice = AchievementList.Notice("Unsupported Game Version", "Not tested.")) { activity ->
            val texts = activity.window.decorView.texts()

            assertTrue("$texts", texts.containsAll(listOf("UNSUPPORTED GAME VERSION", "Not tested.")))
            assertFalse("no counts of nothing: $texts", texts.any { it.contains("0/0") })
            assertFalse(activity.getString(R.string.achievements_none) in texts)
            assertFalse(activity.getString(R.string.achievements_locked).uppercase() in texts)
        }

    @Test fun theDpadStartsOnTheFirstAchievement() = onPage(listOf(collector, firstSteps)) { activity ->
        assertTrue("First Steps" in (activity.window.decorView.findFocus()?.texts() ?: emptyList()))
    }

    @Test fun anotherPlayersListIsNotShown() = onPage(listOf(firstSteps), player = "gary") { activity ->
        val texts = activity.window.decorView.texts()

        assertFalse("First Steps" in texts)
        assertTrue(activity.getString(R.string.achievements_none) in texts)
    }
}
