package com.khumam.gbaduo.player

import android.content.Context
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.AchievementList

/** The achievement list in the menu's look, over the game from the quick menu. Rows are for reading; B closes it. */
fun showAchievements(context: Context, list: AchievementList, onClose: () -> Unit = {}): PixelMenuDialog {
    val rows = list.items.map { item ->
        val head = listOfNotNull(
            "${if (item.unlocked) "✓" else "○"} ${item.title}",
            context.resources.getQuantityString(R.plurals.ra_points, item.points, item.points),
            item.progress.takeIf { it.isNotEmpty() && !item.unlocked },
        ).joinToString(" · ")
        "$head\n${item.description}" to {}
    }
    val summary = context.getString(R.string.achievements_summary, list.unlocked, list.items.size, list.earnedPoints, list.points)
    return PixelMenuDialog(context, context.getString(R.string.achievements_title), rows)
        .withMessage(summary)
        .keepOpen()
        .apply { setOnCancelListener { onClose() } }
        .also { it.show() }
}
