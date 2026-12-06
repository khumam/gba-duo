package com.khumam.gbaduo.settings

import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.view.children
import com.khumam.gbaduo.R
import com.khumam.gbaduo.controls.TouchButton
import com.khumam.gbaduo.controls.TouchControlsSettings
import com.khumam.gbaduo.controls.TouchLayout
import com.khumam.gbaduo.controls.TouchPosition
import com.khumam.gbaduo.library.ui.OutlineText
import com.khumam.gbaduo.player.TouchControllerView
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w640dp-h360dp-land-mdpi")
class TouchLayoutActivityTest {
    @Test fun dragSavesTheNewPositionAndResetRestoresTheDefault() {
        Robolectric.buildActivity(TouchLayoutActivity::class.java).use { controller ->
            val activity = controller.setup().get()
            val root = root(activity)
            val preview = preview(activity)
            root.measure(exact(640), exact(360))
            root.layout(0, 0, 640, 360)

            val bounds = activity.windowManager.currentWindowMetrics.bounds
            val width = bounds.width().toFloat()
            val height = bounds.height().toFloat()
            val initial = TouchLayout(width, height, 1f).a
            val scale = minOf(preview.width / width, preview.height / height)
            val left = (preview.width - width * scale) / 2
            val top = (preview.height - height * scale) / 2
            touch(preview, MotionEvent.ACTION_DOWN, left + initial.cx * scale, top + initial.cy * scale)
            touch(preview, MotionEvent.ACTION_MOVE, preview.width / 2f, preview.height / 2f)
            touch(preview, MotionEvent.ACTION_UP, preview.width / 2f, preview.height / 2f)

            assertTrue(TouchControlsSettings.positions(activity).isEmpty())
            click(activity, R.string.controls_touch_layout_save)
            assertButtonCentered(TouchControlsSettings.positions(activity))
        }

        Robolectric.buildActivity(TouchLayoutActivity::class.java).use { controller ->
            val activity = controller.setup().get()
            val preview = preview(activity)
            assertButtonCentered(preview.positions)
            click(activity, R.string.controls_touch_layout_reset)
            assertTrue(preview.positions.isEmpty())
            click(activity, R.string.controls_touch_layout_save)
            assertTrue(TouchControlsSettings.positions(activity).isEmpty())
        }
    }

    @Test
    @Config(qualifiers = "w538dp-h468dp-land-mdpi")
    fun titleAndActionsHaveRoomOnTheThorCompanionDisplay() {
        val controllerBackWidth = Robolectric.buildActivity(ControllerActivity::class.java).use { controller ->
            val activity = controller.setup().get()
            val root = activity.findViewById<FrameLayout>(android.R.id.content).getChildAt(0) as LinearLayout
            root.measure(exact(538), exact(468))
            root.layout(0, 0, 538, 468)
            assertEquals(3, root.childCount)
            (root.getChildAt(0) as LinearLayout).getChildAt(0).width
        }
        Robolectric.buildActivity(TouchLayoutActivity::class.java).use { controller ->
            val activity = controller.setup().get()
            val root = root(activity)
            root.measure(exact(538), exact(468))
            root.layout(0, 0, 538, 468)

            val header = root.getChildAt(0) as LinearLayout
            val heading = header.getChildAt(1) as OutlineText
            assertTrue(heading.isAccessibilityHeading)
            assertEquals(activity.getString(R.string.controls_touch_layout), heading.contentDescription)
            assertCompactActions(activity)
            assertHeaderActions(activity)
            assertEquals(controllerBackWidth, label(activity, R.string.back).width)
            val previewHeight = preview(activity).height
            assertTrue("Preview height is $previewHeight dp", previewHeight >= 320)
        }
    }

    @Test
    @Config(qualifiers = "w420dp-h320dp-land-mdpi")
    fun compactWindowKeepsActionsSizedToTheirLabels() {
        Robolectric.buildActivity(TouchLayoutActivity::class.java).use { controller ->
            val activity = controller.setup().get()
            val root = root(activity)
            root.measure(exact(420), exact(320))
            root.layout(0, 0, 420, 320)

            assertCompactActions(activity)
            assertHeaderActions(activity)
            assertTrue(preview(activity).height >= 190)
        }
    }

    private fun root(activity: TouchLayoutActivity): LinearLayout =
        activity.findViewById<FrameLayout>(android.R.id.content).getChildAt(0) as LinearLayout

    private fun preview(activity: TouchLayoutActivity): TouchControllerView =
        (root(activity).getChildAt(1) as LinearLayout).children.filterIsInstance<TouchControllerView>().single()

    private fun assertButtonCentered(positions: Map<TouchButton, TouchPosition>) {
        assertEquals(setOf(TouchButton.A), positions.keys)
        val position = positions.getValue(TouchButton.A)
        assertEquals(0.5f, position.x, 0.001f)
        assertEquals(0.5f, position.y, 0.001f)
    }

    private fun label(activity: TouchLayoutActivity, id: Int): TextView {
        val text = activity.getString(id)
        val matches = ArrayList<View>()
        root(activity).findViewsWithText(matches, text, View.FIND_VIEWS_WITH_TEXT)
        return matches.filterIsInstance<TextView>().single { it.text == text }
    }

    private fun assertCompactActions(activity: TouchLayoutActivity) {
        for (id in listOf(R.string.back, R.string.controls_touch_layout_reset, R.string.controls_touch_layout_save)) {
            val button = label(activity, id)
            assertEquals(ViewGroup.LayoutParams.WRAP_CONTENT, button.layoutParams.width)
            assertEquals(44, button.height)
            assertEquals(13f, button.textSize, 0.1f)
        }
    }

    private fun assertHeaderActions(activity: TouchLayoutActivity) {
        val root = root(activity)
        val header = root.getChildAt(0) as LinearLayout
        val save = label(activity, R.string.controls_touch_layout_save)
        assertEquals(2, root.childCount)
        assertEquals(label(activity, R.string.controls_touch_layout_reset), header.getChildAt(2))
        assertEquals(save, header.getChildAt(3))
        assertEquals(header.width - header.paddingRight, save.right)
    }

    private fun click(activity: TouchLayoutActivity, id: Int) = assertTrue(label(activity, id).performClick())

    private fun touch(preview: TouchControllerView, action: Int, x: Float, y: Float) {
        val event = MotionEvent.obtain(0L, 0L, action, x, y, 0)
        try {
            assertTrue(preview.dispatchTouchEvent(event))
        } finally {
            event.recycle()
        }
    }

    private fun exact(size: Int) = View.MeasureSpec.makeMeasureSpec(size, View.MeasureSpec.EXACTLY)
}
