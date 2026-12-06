package com.khumam.gbaduo.controls

import android.content.Context
import com.khumam.gbaduo.emu.GbaKeys
import kotlin.math.atan2
import kotlin.math.hypot

/** Settings > Controller > Touch controller: off by default. Read as a game starts. */
object TouchControlsSettings {
    private const val PREFS = "controls"
    private const val KEY = "touch_overlay"
    private const val POSITIONS = "touch_positions"

    fun enabled(context: Context): Boolean =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY, false)

    fun setEnabled(context: Context, on: Boolean) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY, on).apply()
    }

    fun positions(context: Context): Map<TouchButton, TouchPosition> =
        decodePositions(context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(POSITIONS, null))

    fun savePositions(context: Context, positions: Map<TouchButton, TouchPosition>) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
            .putString(POSITIONS, encodePositions(positions)).apply()
    }

    internal fun encodePositions(positions: Map<TouchButton, TouchPosition>): String =
        positions.entries.joinToString(";") { (button, position) -> "${button.name}:${position.x}:${position.y}" }

    internal fun decodePositions(encoded: String?): Map<TouchButton, TouchPosition> = buildMap {
        for (entry in encoded.orEmpty().split(';')) {
            val parts = entry.split(':')
            if (parts.size != 3) continue
            val button = TouchButton.entries.firstOrNull { it.name == parts[0] } ?: continue
            val x = parts[1].toFloatOrNull() ?: continue
            val y = parts[2].toFloatOrNull() ?: continue
            if (x in 0f..1f && y in 0f..1f) put(button, TouchPosition(x, y))
        }
    }
}

enum class TouchButton(val bits: Int) {
    DPAD(0), A(GbaKeys.A), B(GbaKeys.B), MENU(TouchLayout.MENU),
    L(GbaKeys.L), R(GbaKeys.R), SELECT(GbaKeys.SELECT), START(GbaKeys.START),
}

/** A button centre as fractions of the game screen's width and height. */
data class TouchPosition(val x: Float, val y: Float)

/**
 * Where the on-screen GBA buttons sit on a landscape screen of [width] × [height] px, and
 * which `GbaKeys` bits a touch at a point presses. Pure (no Android types), so it is unit tested.
 *
 * D-pad bottom-left, A and B bottom-right (A higher, as on the GBA), L and R in the top
 * corners, Select and Start along the bottom middle, and a small menu button under L.
 * [density] is px per dp.
 */
class TouchLayout(
    val width: Float,
    val height: Float,
    density: Float,
    private val positions: Map<TouchButton, TouchPosition> = emptyMap(),
) {

    /** A round button. */
    data class Round(val button: TouchButton, val label: String, val cx: Float, val cy: Float, val r: Float) {
        val bits get() = button.bits
    }

    /** A rounded-rectangle button (shoulders, Select/Start). */
    data class Pill(val button: TouchButton, val label: String, val left: Float, val top: Float, val right: Float, val bottom: Float) {
        val bits get() = button.bits
        val cx get() = (left + right) / 2
        val cy get() = (top + bottom) / 2
    }

    data class DragTarget(val button: TouchButton, val x: Float, val y: Float, val halfWidth: Float, val halfHeight: Float)

    val margin = 20f * density
    /** Face-button radius. */
    val r = (height * 0.075f).coerceIn(26f * density, 40f * density)

    /** D-pad: centre and half the cross's span. */
    val dpadR = r * 2.3f
    private val dpadCentre = centre(TouchButton.DPAD, margin + dpadR, height - margin - dpadR, dpadR, dpadR)
    val dpadX = dpadCentre.first
    val dpadY = dpadCentre.second

    private val faceY = height - margin - dpadR
    val a = round(TouchButton.A, "A", width - margin - r, faceY - r * 0.75f, r)
    val b = round(TouchButton.B, "B", width - margin - r * 3.4f, faceY + r * 0.75f, r)
    val menu = round(TouchButton.MENU, "≡", margin + r * 0.7f, margin + r * 1.5f + r * 0.6f + 12f * density, r * 0.6f)

    private val shoulderW = r * 3.4f
    private val shoulderH = r * 1.5f
    val l = pill(TouchButton.L, "L", margin, margin, margin + shoulderW, margin + shoulderH)
    val rShoulder = pill(TouchButton.R, "R", width - margin - shoulderW, margin, width - margin, margin + shoulderH)

    private val smallW = r * 2.2f
    private val smallH = r * 0.85f
    private val smallGap = r * 0.4f
    private val smallBottom = height - margin * 0.6f
    val select = pill(TouchButton.SELECT, "SELECT", width / 2 - smallGap / 2 - smallW, smallBottom - smallH, width / 2 - smallGap / 2, smallBottom)
    val start = pill(TouchButton.START, "START", width / 2 + smallGap / 2, smallBottom - smallH, width / 2 + smallGap / 2 + smallW, smallBottom)

    val rounds = listOf(a, b, menu)
    val pills = listOf(l, rShoulder, select, start)

    private fun round(button: TouchButton, label: String, x: Float, y: Float, radius: Float): Round {
        val (cx, cy) = centre(button, x, y, radius, radius)
        return Round(button, label, cx, cy, radius)
    }

    private fun pill(button: TouchButton, label: String, left: Float, top: Float, right: Float, bottom: Float): Pill {
        val position = positions[button] ?: return Pill(button, label, left, top, right, bottom)
        val halfWidth = (right - left) / 2
        val halfHeight = (bottom - top) / 2
        val cx = clampCentre(position.x * width, halfWidth, width)
        val cy = clampCentre(position.y * height, halfHeight, height)
        return Pill(button, label, cx - halfWidth, cy - halfHeight, cx + halfWidth, cy + halfHeight)
    }

    private fun centre(button: TouchButton, x: Float, y: Float, halfWidth: Float, halfHeight: Float): Pair<Float, Float> {
        val position = positions[button] ?: return x to y
        return clampCentre(position.x * width, halfWidth, width) to clampCentre(position.y * height, halfHeight, height)
    }

    /** Picks the visible button for dragging. The D-pad's neutral centre is draggable too. */
    fun dragTargetAt(x: Float, y: Float): DragTarget? {
        for (pill in pills.asReversed()) {
            if (x in pill.left..pill.right && y in pill.top..pill.bottom) {
                return DragTarget(pill.button, pill.cx, pill.cy, (pill.right - pill.left) / 2, (pill.bottom - pill.top) / 2)
            }
        }
        for (round in rounds.asReversed()) {
            if (hypot(x - round.cx, y - round.cy) <= round.r) {
                return DragTarget(round.button, round.cx, round.cy, round.r, round.r)
            }
        }
        if (hypot(x - dpadX, y - dpadY) <= dpadR) return DragTarget(TouchButton.DPAD, dpadX, dpadY, dpadR, dpadR)
        return null
    }

    fun movedPosition(target: DragTarget, x: Float, y: Float): TouchPosition = TouchPosition(
        clampCentre(x, target.halfWidth, width) / width,
        clampCentre(y, target.halfHeight, height) / height,
    )

    private fun clampCentre(value: Float, halfSize: Float, span: Float): Float {
        val inset = minOf(halfSize, span / 2)
        return value.coerceIn(inset, span - inset)
    }

    /** The bits a finger at ([x], [y]) presses, including [MENU]; 0 for empty space. */
    fun hit(x: Float, y: Float): Int {
        dpad(x, y).let { if (it != 0) return it }
        val onA = hypot(x - a.cx, y - a.cy) <= a.r * ROUND_SLOP
        val onB = hypot(x - b.cx, y - b.cy) <= b.r * ROUND_SLOP
        if (onA || onB) return (if (onA) a.bits else 0) or (if (onB) b.bits else 0)
        if (hypot(x - menu.cx, y - menu.cy) <= menu.r * ROUND_SLOP) return MENU
        val pad = r * 0.3f
        for (p in pills) {
            if (x >= p.left - pad && x <= p.right + pad && y >= p.top - pad && y <= p.bottom + pad) return p.bits
        }
        return 0
    }

    /** Eight-way: each direction owns a 45° slice, so diagonals are two bits. Nothing near the very centre. */
    private fun dpad(x: Float, y: Float): Int {
        val dx = x - dpadX
        val dy = y - dpadY
        val dist = hypot(dx, dy)
        if (dist > dpadR * DPAD_REACH || dist < dpadR * DPAD_DEAD) return 0
        // 0° = right, counter-clockwise, screen y flipped so up is positive.
        var deg = Math.toDegrees(atan2(-dy.toDouble(), dx.toDouble()))
        if (deg < 0) deg += 360.0
        return when (((deg + 22.5) / 45.0).toInt() % 8) {
            0 -> GbaKeys.RIGHT
            1 -> GbaKeys.RIGHT or GbaKeys.UP
            2 -> GbaKeys.UP
            3 -> GbaKeys.UP or GbaKeys.LEFT
            4 -> GbaKeys.LEFT
            5 -> GbaKeys.LEFT or GbaKeys.DOWN
            6 -> GbaKeys.DOWN
            else -> GbaKeys.DOWN or GbaKeys.RIGHT
        }
    }

    companion object {
        /** Not a GBA key: the button that opens the quick menu. */
        const val MENU = 1 shl 16
        const val GAME_BITS = 0x3FF

        private const val ROUND_SLOP = 1.25f
        private const val DPAD_REACH = 1.3f
        private const val DPAD_DEAD = 0.18f
    }
}
