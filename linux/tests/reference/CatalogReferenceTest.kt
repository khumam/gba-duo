package com.khumam.gbaduo.settings

import android.content.Intent
import com.khumam.gbaduo.companion.CatalogPack
import com.khumam.gbaduo.companion.CompanionCard
import com.khumam.gbaduo.companion.ui.CompanionShelfActivity
import android.graphics.Bitmap
import android.graphics.Canvas
import android.os.Bundle
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import com.khumam.gbaduo.R
import com.khumam.gbaduo.library.ui.Pixel
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File

// Exercise the same Android page and card widgets as PackCatalogActivity without starting its HTTP worker.
class CatalogFixture : PixelPage() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        page(getString(R.string.pack_web_title), listOf("▲ ▼" to "Choose", "A" to "Download", "B" to "Back"))
        val results = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        content.addView(results, spaced(8))
        for (title in listOf("Daybreak Companion", "Pocket Menu")) {
            val (card, _) = menuCard(R.drawable.ic_settings, Pixel.PINK, title,
                "v1.0 · Sample\nMap, party and items on the companion screen.") {}
            content.removeView(card)
            results.addView(card, spaced(12))
        }
        results.getChildAt(0).apply { isFocusableInTouchMode = true; requestFocus() }
    }
}

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "w960dp-h540dp-land-mdpi")
class CatalogReferenceTest {
    @Test fun render() {
        val act = Robolectric.buildActivity(CatalogFixture::class.java).create().start().get()
        capture(act, "catalog")
        val cls = CompanionShelfActivity::class.java
        val activity = Robolectric.buildActivity(cls, Intent().putExtra(CompanionShelfActivity.EXTRA_FOCUS, true)).create().start().get()
        val cards = listOf("Daybreak Companion", "Pocket Menu").map {
            CompanionCard.Web(CatalogPack("day", it, "Map, party and items on the companion screen.",
                "1.0", "Sample", false, "", null, emptyList(), null, false), false)
        } + CompanionCard.Import
        cls.getDeclaredMethod("render", List::class.java, Boolean::class.javaPrimitiveType)
            .apply { isAccessible = true }.invoke(activity, cards, true)
        val row = cls.getDeclaredField("row").apply { isAccessible = true }.get(activity) as LinearLayout
        row.getChildAt(0).apply { isFocusableInTouchMode = true; requestFocus() }
        val status = cls.getDeclaredField("statusText").apply { isAccessible = true }.get(activity) as android.widget.TextView
        status.text = "2 PACKS · UPDATED JUST NOW"
        val dot = cls.getDeclaredField("statusDot").apply { isAccessible = true }.get(activity) as View
        dot.setBackgroundColor(0xffa8e6b0.toInt())
        capture(activity, "browser")
        // The production refresh calls showNoPack after render, even for unchanged cards.
        val info = com.khumam.gbaduo.companion.CatalogInfo(System.currentTimeMillis(), false)
        cls.getDeclaredMethod("showStatus", List::class.java, info.javaClass)
            .apply { isAccessible = true }.invoke(activity, cards, info)
        val game = com.khumam.gbaduo.storage.GameStorage::class.java
        val storage = game.getDeclaredConstructor(File::class.java).apply { isAccessible = true }
            .newInstance(File(activity.cacheDir, "unassigned-game"))
        cls.getDeclaredMethod("showNoPack", game).apply { isAccessible = true }.invoke(activity, storage)
        val button = cls.getDeclaredField("noPackButton").apply { isAccessible = true }.get(activity) as View
        check(button.visibility == View.VISIBLE && button.isActivated)
        // This activity isn't attached to a ViewRoot in the offline fixture.
        // Invalidate the cached EXACTLY measurements up through the strip.
        var parent: View? = button
        while (parent != null) {
            parent.forceLayout()
            parent = parent.parent as? View
        }
        capture(activity, "browser-unassigned")
        check(button.width > 0 && button.height > 0)
    }

    private fun capture(act: PixelPage, name: String) {
        val root = act.findViewById<ViewGroup>(android.R.id.content).getChildAt(0)
        root.background = act.window.decorView.background
        fun exact(size: Int) = View.MeasureSpec.makeMeasureSpec(size, View.MeasureSpec.EXACTLY)
        root.measure(exact(960), exact(540))
        root.layout(0, 0, 960, 540)
        val image = Bitmap.createBitmap(960, 540, Bitmap.Config.ARGB_8888)
        root.draw(Canvas(image))
        File("../linux/build/ref-$name.png").outputStream().use { image.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }
}
