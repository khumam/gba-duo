package com.khumam.gbaduo.settings

import android.content.Intent
import android.os.Bundle
import android.widget.TextView
import com.khumam.gbaduo.R
import com.khumam.gbaduo.controls.TouchControlsSettings
import com.khumam.gbaduo.library.ui.Pixel

/** Settings > Controller: physical buttons, hotkeys, and on-screen controls. */
class ControllerActivity : PixelPage() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        page(getString(R.string.controls_title))
        val (buttons, _) = menuCard(R.drawable.ic_settings, Pixel.YELLOW,
            getString(R.string.controls_buttons_title), getString(R.string.controls_buttons_summary)) {
            startActivity(Intent(this, ButtonMappingActivity::class.java))
        }
        menuCard(R.drawable.ic_settings, Pixel.MINT,
            getString(R.string.controls_hotkeys_title), getString(R.string.controls_hotkeys_summary)) {
            startActivity(Intent(this, HotkeysActivity::class.java))
        }
        touchSummary = menuCard(R.drawable.ic_settings, Pixel.CORAL, getString(R.string.controls_touch_title), "") {
            TouchControlsSettings.setEnabled(this, !TouchControlsSettings.enabled(this))
            renderTouch()
        }.second
        renderTouch()
        menuCard(R.drawable.ic_settings, Pixel.CORAL,
            getString(R.string.controls_touch_layout), getString(R.string.controls_touch_layout_summary)) {
            startActivity(Intent(this, TouchLayoutActivity::class.java))
        }
        focusFirst(buttons)
    }

    private lateinit var touchSummary: TextView

    private fun renderTouch() {
        touchSummary.text = getString(if (TouchControlsSettings.enabled(this)) R.string.controls_touch_on else R.string.controls_touch_off)
    }
}
