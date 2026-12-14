package com.khumam.gbaduo.settings

import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.TextView
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.Achievement
import com.khumam.gbaduo.achievements.AchievementList
import com.khumam.gbaduo.achievements.RetroAchievements
import com.khumam.gbaduo.library.ui.Fonts
import com.khumam.gbaduo.library.ui.Pixel
import com.khumam.gbaduo.library.ui.PixelBoxDrawable
import java.io.File

/**
 * Game settings > Achievements: this game's RetroAchievements set as last recorded for the account in
 * use, what's unlocked first. Read only; the quick menu has its own list over the game.
 */
class AchievementsActivity : PixelPage() {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val dir = intent.getStringExtra(GameSettingsActivity.EXTRA_GAME_DIR) ?: return finish()
        RetroAchievements.init(this)   // whose list to show
        val list = AchievementList.load(File(dir, AchievementList.FILE_NAME), RetroAchievements.storedUsername)
        page(getString(R.string.achievements_title), listOf("▲ ▼" to getString(R.string.hint_scroll), "B" to getString(R.string.hint_back)))

        val platform = intent.getStringExtra(GameSettingsActivity.EXTRA_PLATFORM).orEmpty()
        val title = intent.getStringExtra(GameSettingsActivity.EXTRA_TITLE).orEmpty()
        // One readout, so the list starts high on a short screen.
        val readout = mutableListOf(platform to title)
        if (list != null && list.items.isNotEmpty()) {
            readout += getString(R.string.achievements_unlocked) to "${list.unlocked}/${list.items.size}"
            readout += getString(R.string.ra_points_label) to "${list.earnedPoints}/${list.points}"
        }
        content.addView(hud(readout), spaced(0, ViewGroup.LayoutParams.WRAP_CONTENT))
        if (list == null) {
            note(getString(R.string.achievements_none))
            return
        }
        list.notice?.let {
            content.addView(label(it.title), spaced(18))
            note(it.description, top = 8)
        }
        if (list.items.isEmpty() && list.notice == null) note(getString(R.string.ra_no_achievements))

        val (done, left) = list.items.partition { it.unlocked }
        val cards = section(R.string.achievements_unlocked, done) + section(R.string.achievements_locked, left)
        cards.firstOrNull()?.let(::focusFirst)
    }

    private fun section(title: Int, items: List<Achievement>): List<View> {
        if (items.isEmpty()) return emptyList()
        content.addView(label(getString(title)), spaced(18))
        return items.map(::card)
    }

    /** A lavender card that only takes focus, so the D-pad scrolls the list: mark, name and task, points. */
    private fun card(item: Achievement): View {
        val box = PixelBoxDrawable(this, Pixel.LAVENDER, shadowDp = 6f, shadowColor = SHADE, focusedFill = Pixel.YELLOW)
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = box
            setPadding(dp(14), dp(10), dp(16) + box.shadow.toInt(), dp(10) + box.shadow.toInt())
            isFocusable = true
        }
        val mark = text(if (item.unlocked) "✓" else "", 20f, Pixel.INK).apply {
            gravity = Gravity.CENTER
            contentDescription = getString(if (item.unlocked) R.string.achievements_unlocked else R.string.achievements_locked)
            background = PixelBoxDrawable(context, if (item.unlocked) Pixel.MINT else Pixel.SCREEN, shadowDp = 0f, borderDp = 3f)
        }
        card.addView(mark, LinearLayout.LayoutParams(dp(40), dp(40)))

        val words = column(
            text(item.title, 15f, Pixel.INK, Fonts.body(this, 700)),
            text(item.description, 13f, Pixel.INK_SOFT),
        )
        card.addView(words, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f).apply { marginStart = dp(14) })

        val points = resources.getQuantityString(R.plurals.ra_points, item.points, item.points)
        val progress = item.progress.takeIf { it.isNotEmpty() && !item.unlocked }
        val side = column(
            text(points, 13f, Pixel.INK, Fonts.display(this, bold = true)),
            progress?.let { text(it, 12f, Pixel.INK_SOFT, Fonts.display(this)) },
        ).apply { gravity = Gravity.END }
        card.addView(side, LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT)
            .apply { marginStart = dp(12) })

        content.addView(card, spaced(12))
        return card
    }

    private fun text(value: String, size: Float, color: Int, face: android.graphics.Typeface = Fonts.body(this, 500)) =
        TextView(this).apply {
            text = value
            typeface = face
            textSize = size
            setTextColor(color)
        }

    private fun column(vararg children: View?) = LinearLayout(this).apply {
        orientation = LinearLayout.VERTICAL
        children.filterNotNull().forEach { addView(it) }
    }
}
