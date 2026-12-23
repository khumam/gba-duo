package com.khumam.gbaduo.settings

import android.app.AlertDialog
import com.khumam.gbaduo.R
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Canvas
import android.os.Looper
import android.view.View
import androidx.core.view.allViews
import android.widget.FrameLayout
import com.khumam.gbaduo.achievements.Achievement
import com.khumam.gbaduo.achievements.AchievementList
import com.khumam.gbaduo.achievements.AchievementPopups
import com.khumam.gbaduo.achievements.RetroAchievements
import com.khumam.gbaduo.player.showAchievements
import java.io.File
import java.time.Duration
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** Identical offline rows to tests/library.cpp, using the Android views directly. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "w960dp-h540dp-land-mdpi")
class AchievementAuditTest {
    @get:Rule val temp = TemporaryFolder()
    private fun render(view: View, name: String, dialog: Boolean = false) {
        val w = if (dialog) 380 else 960
        view.measure(View.MeasureSpec.makeMeasureSpec(w, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(540, if (dialog) View.MeasureSpec.AT_MOST else View.MeasureSpec.EXACTLY))
        view.layout(0, 0, w, view.measuredHeight)
        val bmp = Bitmap.createBitmap(960, 540, Bitmap.Config.ARGB_8888)
        val canvas = Canvas(bmp)
        canvas.drawColor(if (dialog) 0xff293b57.toInt() else 0xff3c557d.toInt())
        canvas.translate((960-w)/2f, (540-view.measuredHeight)/2f)
        view.draw(canvas)
        val dir = File("../linux/build/android-achievements").apply { mkdirs() }
        File(dir,"$name.png").outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG,100,it) }
    }
    @Test fun capture() {
        val app = RuntimeEnvironment.getApplication()
        val dir = temp.newFolder()
        val list = AchievementList("Tester", listOf(
            Achievement("Treasure hunter", "Collect every treasure in the forest, then return to the village.", 10, false, "7/12"),
            Achievement("First steps", "Finish the first level.", 5, true, "1/1"),
            Achievement("Perfect score", "Complete the final stage without losing a life.", 25, false, "25%"),
        ))
        list.save(File(dir, AchievementList.FILE_NAME))
        app.getSharedPreferences("retroachievements", Context.MODE_PRIVATE).edit().putString("username","Tester").commit()
        val intent = Intent(app, AchievementsActivity::class.java)
            .putExtra(GameSettingsActivity.EXTRA_GAME_DIR, dir.absolutePath)
            .putExtra(GameSettingsActivity.EXTRA_TITLE, "Daybreak")
            .putExtra(GameSettingsActivity.EXTRA_PLATFORM, "GBA")
        Robolectric.buildActivity(AchievementsActivity::class.java,intent).use { ctl ->
            val activity = ctl.setup().get()
            val looper = shadowOf(Looper.getMainLooper())
            looper.idleFor(Duration.ofMillis(350))
            ctl.windowFocusChanged(true)
            val card = activity.window.decorView.allViews.first { it.isFocusedByDefault }
            check(card.requestFocusFromTouch())
            looper.idle()
            render(activity.window.decorView,"achievements")
            val dialog = showAchievements(activity,list)
            looper.idle()
            render(dialog.findViewById(android.R.id.content),"achievement-dialog",true)
            dialog.dismiss()
            val labels = with(activity) {
                listOf(getString(R.string.resume), getString(R.string.companion_show),
                    getString(R.string.save_state), getString(R.string.load_state),
                    getString(R.string.ff_speed, 2), getString(R.string.rewind_speed, 1),
                    getString(R.string.shader_label, "Off"), getString(R.string.tilt_label, "Off"),
                    getString(R.string.scale_label_off), getString(R.string.quit))
            }
            val pause = com.khumam.gbaduo.player.PixelMenuDialog(activity,
                activity.getString(R.string.quick_menu_title), labels.map { it to {} })
            pause.show()
            looper.idle()
            render(pause.findViewById(android.R.id.content), "quick-menu", true)
            pause.dismiss()
            for ((name, title) in listOf("save-slots" to R.string.save_state, "load-slots" to R.string.load_state)) {
                val slots = com.khumam.gbaduo.player.PixelMenuDialog(activity, activity.getString(title),
                    (1..9).map { activity.getString(R.string.slot_empty, it) to {} })
                slots.show()
                looper.idle()
                render(slots.findViewById(android.R.id.content), name, true)
                slots.dismiss()
            }
            // Same platform AlertDialog and resources as HotkeyActions.confirmExit().
            val exit = AlertDialog.Builder(activity)
                .setTitle(R.string.hotkey_exit_title)
                .setMessage(R.string.hotkey_exit_message)
                .setPositiveButton(R.string.quit, null)
                .setNegativeButton(R.string.hotkey_keep_playing, null)
                .show()
            looper.idle()
            val decor = exit.window!!.decorView
            val bitmap = Bitmap.createBitmap(960, 540, Bitmap.Config.ARGB_8888)
            val canvas = Canvas(bitmap)
            canvas.drawColor(0xff1e2a3e.toInt())
            canvas.translate((960 - decor.width) / 2f, (540 - decor.height) / 2f)
            decor.draw(canvas)
            File("../linux/build/android-achievements/exit-dialog.png").outputStream().use {
                bitmap.compress(Bitmap.CompressFormat.PNG, 100, it)
            }
            exit.dismiss()
            val overlay = FrameLayout(activity)
            activity.setContentView(overlay)
            val popup = AchievementPopups(overlay,false)
            popup.onEvent(RetroAchievements.EVENT_ACHIEVEMENT,"First steps","Finish the first level.",5,null)
            looper.idleFor(Duration.ofMillis(300))
            render(overlay,"achievement-popup")
            popup.detach()
        }
    }
}
