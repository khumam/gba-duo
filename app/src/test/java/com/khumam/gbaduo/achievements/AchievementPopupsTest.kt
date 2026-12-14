package com.khumam.gbaduo.achievements

import android.app.Activity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.TextView
import androidx.core.view.children
import com.khumam.gbaduo.R
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w640dp-h360dp-land-mdpi")
class AchievementPopupsTest {

    private fun View.views(): Sequence<View> =
        sequenceOf(this) + if (this is ViewGroup) children.flatMap { it.views() } else emptySequence()

    @Test fun aWarningIsAnnouncedAsAWarningNotAsAnUnlock() {
        val activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        val container = FrameLayout(activity).also(activity::setContentView)

        AchievementPopups(container, hardcoreRules = false).onEvent(
            RetroAchievements.EVENT_WARNING, "Warning: Unknown Emulator", "Hardcore unlocks cannot be earned using this emulator.", 0, null,
        )

        val texts = container.views().filterIsInstance<TextView>().map { it.text.toString() }.toList()
        assertTrue("$texts", texts.containsAll(listOf(
            activity.getString(R.string.ra_warning).uppercase(), "Unknown Emulator", "Hardcore unlocks cannot be earned using this emulator.",
        )))
        assertFalse(activity.getString(R.string.ra_unlocked).uppercase() in texts)
    }
}
