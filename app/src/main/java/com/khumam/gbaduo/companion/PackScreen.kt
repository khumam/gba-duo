package com.khumam.gbaduo.companion

import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.min

/**
 * The screen a pack was drawn for, and how it is shown on another one (manifest `screen`, optional):
 *
 * ```json
 * "screen": { "width": 538, "height": 468, "fit": "contain" }
 * ```
 *
 * - `contain` (the default): on a screen of another size or shape the pack is laid out at its own size, exactly as
 *   designed, then scaled evenly to fit and centered; the spare bands take the pack's background colour.
 * - `native`: the pack is laid out at whatever size the screen is (a pack that reflows by itself).
 *
 * Without `screen`, a pack is taken to be drawn for the Thor's bottom screen (538 x 468 dp), where every official pack
 * was made. On a screen within [TOLERANCE] of the design size the pack is laid out natively, as before (no scaling).
 * Pure, no Android deps.
 */
data class PackScreen(val width: Float, val height: Float, val fit: Fit = Fit.CONTAIN) {

    enum class Fit { CONTAIN, NATIVE }

    /** Where the pack goes on a screen: laid out at [width] x [height] dp, drawn [scale] times that size, centered. */
    data class Placement(val width: Float, val height: Float, val scale: Float)

    /** How to show the pack on a [screenWidth] x [screenHeight] dp screen; null: lay it out at the screen's own size. */
    fun place(screenWidth: Float, screenHeight: Float): Placement? {
        if (fit == Fit.NATIVE || screenWidth <= 0f || screenHeight <= 0f) return null
        if (abs(screenWidth - width) <= width * TOLERANCE && abs(screenHeight - height) <= height * TOLERANCE) return null
        return Placement(width, height, min(screenWidth / width, screenHeight / height))
    }

    companion object {
        /** The Thor's bottom screen, in dp: the size every pack so far was designed on. */
        val DEFAULT = PackScreen(538f, 468f)

        /** A screen this close to the design size (3%: dp rounding, a status bar) keeps the native layout. */
        const val TOLERANCE = 0.03f

        private const val MIN_SIDE = 100f
        private const val MAX_SIDE = 4000f

        /** Reads a manifest's `screen`; anything missing or out of range falls back to [DEFAULT]'s value. */
        fun parse(json: JSONObject?): PackScreen {
            json ?: return DEFAULT
            fun side(key: String, fallback: Float): Float =
                json.optDouble(key, Double.NaN).toFloat().takeIf { !it.isNaN() && it in MIN_SIDE..MAX_SIDE } ?: fallback
            val fit = when (json.optString("fit", "").lowercase()) {
                "native" -> Fit.NATIVE
                else -> Fit.CONTAIN
            }
            return PackScreen(side("width", DEFAULT.width), side("height", DEFAULT.height), fit)
        }
    }
}
