package com.khumam.gbaduo.settings

import android.os.Bundle
import android.widget.LinearLayout
import com.khumam.gbaduo.R
import com.khumam.gbaduo.controls.TouchControlsSettings
import com.khumam.gbaduo.library.ui.Pixel
import com.khumam.gbaduo.player.TouchControllerView

/** Edits a draft of the global touch layout without starting a game. */
class TouchLayoutActivity : PixelPage() {
    private lateinit var preview: TouchControllerView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val positions = savedInstanceState?.getString(DRAFT)?.let(TouchControlsSettings::decodePositions)
            ?: TouchControlsSettings.positions(this)
        preview = TouchControllerView(this, positions, editing = true)
        val reset = compactButton(getString(R.string.controls_touch_layout_reset), Pixel.LAVENDER, preview::resetPositions)
        val save = compactButton(getString(R.string.controls_touch_layout_save), Pixel.YELLOW) {
            TouchControlsSettings.savePositions(this, preview.positions)
            finish()
        }
        focusFirst(editorPage(getString(R.string.controls_touch_layout), listOf(reset, save)))
        content.setPadding(dp(16), dp(6), dp(16), dp(12))
        note(getString(R.string.controls_touch_layout_hint), top = 0)
        content.addView(preview, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f).apply {
            topMargin = dp(6)
        })
        content.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ ->
            val bounds = windowManager.currentWindowMetrics.bounds
            preview.setPreviewViewport(bounds.width(), bounds.height())
        }

    }

    override fun onSaveInstanceState(outState: Bundle) {
        outState.putString(DRAFT, TouchControlsSettings.encodePositions(preview.positions))
        super.onSaveInstanceState(outState)
    }

    private companion object {
        const val DRAFT = "touch_layout_draft"
    }
}
