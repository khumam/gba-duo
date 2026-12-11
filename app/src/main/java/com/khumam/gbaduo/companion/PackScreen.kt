package com.khumam.gbaduo.companion

import org.json.JSONArray
import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.ln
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
 * `screen` may also be a list of such sizes, for a pack that lays out well at more than one shape:
 *
 * ```json
 * "screen": [{ "width": 538, "height": 468 }, { "width": 624, "height": 468 }]
 * ```
 *
 * The size whose shape (width / height) is closest to the screen's is used, the first one on a tie; the others are
 * kept in [alternates]. Older apps read only an object, so for them a list means the default.
 *
 * Without `screen`, a pack is taken to be drawn for the Thor's bottom screen (538 x 468 dp), where every official pack
 * was made. On a screen within [TOLERANCE] of the design size the pack is laid out natively, as before (no scaling).
 * Pure, no Android deps.
 */
data class PackScreen(
    val width: Float,
    val height: Float,
    val fit: Fit = Fit.CONTAIN,
    val alternates: List<PackScreen> = emptyList(),
) {

    enum class Fit { CONTAIN, NATIVE }

    /** Where the pack goes on a screen: laid out at [width] x [height] dp, drawn [scale] times that size, centered. */
    data class Placement(val width: Float, val height: Float, val scale: Float)

    /** How to show the pack on a [screenWidth] x [screenHeight] dp screen; null: lay it out at the screen's own size. */
    fun place(screenWidth: Float, screenHeight: Float): Placement? {
        if (screenWidth <= 0f || screenHeight <= 0f) return null
        val design = designFor(screenWidth, screenHeight)
        if (design.fit == Fit.NATIVE) return null
        val w = design.width
        val h = design.height
        if (abs(screenWidth - w) <= w * TOLERANCE && abs(screenHeight - h) <= h * TOLERANCE) return null
        return Placement(w, h, min(screenWidth / w, screenHeight / h))
    }

    /**
     * This size or one of [alternates], whichever has the shape closest to a [screenWidth] x [screenHeight] screen,
     * the first on a tie. Under `contain` the closest shape is also the one that leaves the least band area.
     */
    fun designFor(screenWidth: Float, screenHeight: Float): PackScreen {
        if (alternates.isEmpty()) return this
        val screenShape = screenWidth / screenHeight
        return (listOf(this) + alternates).minBy { abs(ln((it.width / it.height) / screenShape)) }
    }

    companion object {
        /** The Thor's bottom screen, in dp: the size every pack so far was designed on. */
        val DEFAULT = PackScreen(538f, 468f)

        /** A screen this close to the design size (3%: dp rounding, a status bar) keeps the native layout. */
        const val TOLERANCE = 0.03f

        private const val MIN_SIDE = 100f
        private const val MAX_SIDE = 4000f

        /**
         * Reads a manifest's `screen`: one object, or a list of them (entries that aren't objects are skipped).
         * Anything missing or out of range falls back to [DEFAULT]'s value; no usable entry gives [DEFAULT].
         */
        fun parse(json: Any?): PackScreen = when (json) {
            is JSONObject -> parseOne(json)
            is JSONArray -> {
                val all = (0 until json.length()).mapNotNull { json.optJSONObject(it) }.map(::parseOne)
                if (all.isEmpty()) DEFAULT else all.first().copy(alternates = all.drop(1))
            }
            else -> DEFAULT
        }

        private fun parseOne(json: JSONObject): PackScreen {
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
