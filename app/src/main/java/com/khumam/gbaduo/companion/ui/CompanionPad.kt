package com.khumam.gbaduo.companion.ui

import android.view.KeyEvent
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.gestures.scrollBy
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.relocation.BringIntoViewRequester
import androidx.compose.foundation.relocation.bringIntoViewRequester
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.khumam.gbaduo.R
import com.khumam.gbaduo.companion.tree.CompanionNode
import com.khumam.gbaduo.companion.tree.CompanionTree
import com.khumam.gbaduo.companion.tree.InputState
import kotlin.math.abs
import kotlinx.coroutines.launch

internal val LocalCompanionPad = compositionLocalOf<CompanionPad?> { null }
private val highlight = Color(0xffffd24a)
private val ink = Color(0xff241a45)

/** Only interactive nodes in the currently composed page register here. Coordinates
 * are unclipped, so a directional step can reveal the next row of a scrolling list. */
internal class CompanionPad(private val back: () -> Boolean) {
    private class Target(val center: Offset, val tree: CompanionTree?, val scroll: ((Int) -> Unit)?, val reveal: () -> Unit)
    var source by mutableStateOf<CompanionNode?>(null)
        private set
    private var payload: Any? = null
    var panning by mutableStateOf(false)
        private set
    private val targets = linkedMapOf<CompanionNode, Target>()
    var selected by mutableStateOf<CompanionNode?>(null)
        private set
    var editor by mutableStateOf<PadEditor?>(null)
        private set
    var active by mutableStateOf(false)
        private set

    private var displacedKey: Int? = null
    fun enter(displaced: Int? = null) {
        displacedKey = displaced
        active = true
    }

    fun label(key: Int, default: String) = if (key == displacedKey) "Select" else default

    fun leave() {
        cancelDrag()
        panning = false
        active = false
        selected = null
        editor = null
        targets.clear()
    }

    fun place(node: CompanionNode, center: Offset, tree: CompanionTree? = null,
              scroll: ((Int) -> Unit)? = null, reveal: () -> Unit) {
        if (active) targets[node] = Target(center, tree, scroll, reveal)
    }

    fun remove(node: CompanionNode) {
        if (source === node || selected === node) cancelDrag()
        targets.remove(node)
        if (selected === node) {
            panning = false
            selected = null
            editor = null
        }
    }

    private fun over(node: CompanionNode?, value: Boolean) {
        if (node != null && source != null && source !== node && node.onDrop != null) {
            targets[node]?.tree?.setDropOver(node, value)
        }
    }

    private fun cancelDrag() {
        val from = source ?: return
        over(selected, false)
        targets[from]?.tree?.setDragging(from, false)
        source = null
        payload = null
    }

    private fun focus(node: CompanionNode) {
        over(selected, false)
        selected = node
        over(node, true)
        targets[node]?.reveal?.invoke()
    }

    fun key(code: Int): Boolean {
        if (!active) return false
        val dx = when (code) { KeyEvent.KEYCODE_DPAD_LEFT -> -1; KeyEvent.KEYCODE_DPAD_RIGHT -> 1; else -> 0 }
        val dy = when (code) { KeyEvent.KEYCODE_DPAD_UP -> -1; KeyEvent.KEYCODE_DPAD_DOWN -> 1; else -> 0 }
        val cancel = code == KeyEvent.KEYCODE_BACK || code == KeyEvent.KEYCODE_BUTTON_B || code == KeyEvent.KEYCODE_ESCAPE
        val confirm = code == KeyEvent.KEYCODE_BUTTON_A || code == KeyEvent.KEYCODE_DPAD_CENTER || code == KeyEvent.KEYCODE_ENTER
        editor?.let {
            when {
                cancel -> editor = null
                dx != 0 || dy != 0 -> it.move(dx, dy)
                confirm -> it.insert(it.letter())
                code == KeyEvent.KEYCODE_BUTTON_X -> it.erase()
                code == KeyEvent.KEYCODE_BUTTON_Y -> it.shift()
                code == KeyEvent.KEYCODE_BUTTON_L1 -> it.insert(' ')
                code == KeyEvent.KEYCODE_BUTTON_START -> { editor = null; it.submit() }
            }
            return true
        }
        if (cancel) {
            if (source != null) cancelDrag()
            else if (panning) panning = false
            else return back()
            return true
        }
        val current = selected
        if (current == null) {
            val first = targets.minWithOrNull(compareBy({ it.value.center.y }, { it.value.center.x }))?.key ?: return false
            focus(first)
            if (dx != 0 || dy != 0) return true
        }
        val node = selected ?: return false
        val origin = targets[node]?.center ?: return false
        val ancestors = generateSequence(node) { it.parent }.filter { it in targets }
        val zoom = ancestors.firstNotNullOfOrNull { it.zoom }
        val scroll = ancestors.firstNotNullOfOrNull { targets[it]?.scroll }
        val step = when (code) {
            KeyEvent.KEYCODE_BUTTON_L1 -> -1
            KeyEvent.KEYCODE_BUTTON_R1 -> 1
            else -> 0
        }
        when {
            source != null && confirm -> {
                val from = source!!
                if (!from.draggable) cancelDrag()
                else if (node !== from && node.onDrop != null) {
                    val value = payload
                    cancelDrag()
                    node.onDrop?.invoke(value)
                }
            }
            code == KeyEvent.KEYCODE_BUTTON_X && !panning -> {
                if (source != null) cancelDrag()
                else if (node.draggable && node.dragPayload != null) {
                    source = node
                    payload = node.dragPayload?.invoke()
                    targets[node]?.tree?.setDragging(node, true)
                }
            }
            code == KeyEvent.KEYCODE_BUTTON_Y && zoom != null && source == null -> panning = !panning
            step != 0 && zoom != null -> {
                val centre = Offset(zoom.size.width / 2f, zoom.size.height / 2f)
                zoom.gesture(centre, Offset.Zero, if (step > 0) 1.25f else .8f)
                zoom.gestureEnd()
            }
            step != 0 && scroll != null -> scroll(step)
            panning && zoom != null -> {
                zoom.gesture(Offset.Zero, Offset(-dx * zoom.size.width / 8f, -dy * zoom.size.height / 8f), 1f)
                zoom.gestureEnd()
            }
            confirm -> node.input?.let { editor = PadEditor(it) } ?: node.onClick?.invoke()
            dx != 0 || dy != 0 -> {
                val next = targets.minByOrNull { (_, t) ->
                    val delta = t.center - origin
                    val forward = delta.x * dx + delta.y * dy
                    val across = abs(delta.y * dx - delta.x * dy)
                    if (forward <= 1f) Float.POSITIVE_INFINITY else forward + across * 3f
                }
                if (next != null) {
                    val delta = next.value.center - origin
                    if (delta.x * dx + delta.y * dy > 1f) focus(next.key)
                    else if (dy != 0) scroll?.invoke(dy)
                }
            }
            else -> return false
        }
        return true
    }
}

internal class PadEditor(val field: InputState) {
    var cursor by mutableIntStateOf(0)
        private set
    var letters by mutableStateOf("abcdefghijklmnopqrstuvwxyz0123456789-._@")
        private set
    fun letter() = letters[cursor]
    fun shift() { letters = if (letters[0] == 'a') letters.uppercase() else letters.lowercase() }
    fun move(dx: Int, dy: Int) {
        cursor = (cursor + dx + 10 * dy + letters.length) % letters.length
    }
    fun insert(char: Char) {
        if (field.text.length < field.maxLength) field.onChange(field.text + char)
    }
    fun erase() {
        val text = field.text
        if (text.isNotEmpty()) field.onChange(text.substring(0, text.offsetByCodePoints(text.length, -1)))
    }
    fun submit() = field.onSubmit(field.text)
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
internal fun Modifier.padTarget(node: CompanionNode, tree: CompanionTree, scroll: ScrollState?): Modifier {
    val pad = LocalCompanionPad.current ?: return this
    val requester = remember(node) { BringIntoViewRequester() }
    val scope = rememberCoroutineScope()
    DisposableEffect(node, pad) { onDispose { pad.remove(node) } }
    return bringIntoViewRequester(requester).onGloballyPositioned { coords ->
        val size = coords.size
        if (size.width <= 0 || size.height <= 0) pad.remove(node)
        else pad.place(node, coords.localToRoot(Offset(size.width / 2f, size.height / 2f)), tree,
            scroll = scroll?.let { state -> { direction ->
                scope.launch { state.scrollBy(direction * size.height * .65f) }
                Unit
            } }) {
            scope.launch { requester.bringIntoView() }
        }
    }.drawWithContent {
        drawContent()
        if (pad.selected === node || pad.source === node) {
            drawRect(ink, style = Stroke(7.dp.toPx()))
            val color = when {
                pad.source === node -> Color(0xffff83bd)
                pad.panning || (pad.source != null && node.onDrop != null) -> Color(0xff58ead0)
                else -> highlight
            }
            drawRect(color, style = Stroke(4.dp.toPx()))
        }
    }
}

@Composable
internal fun PadKeyboard(pad: CompanionPad) {
    val editor = pad.editor ?: return
    val style = TextStyle(color = Color.White, fontSize = 14.sp, fontFamily = FontFamily.Monospace,
        textAlign = TextAlign.Center)
    Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = .65f)).clickable {
        pad.key(KeyEvent.KEYCODE_BUTTON_B)
    }, contentAlignment = Alignment.Center) {
        Column(Modifier.fillMaxWidth().background(ink).padding(6.dp)) {
            BasicText(editor.field.text.takeLast(28) + "▏", Modifier.fillMaxWidth(), style = style, maxLines = 1)
            editor.letters.chunked(10).forEachIndexed { row, letters ->
                Row(Modifier.fillMaxWidth()) {
                    letters.forEachIndexed { col, char ->
                        val picked = row * 10 + col == editor.cursor
                        BasicText(char.toString(), Modifier.weight(1f)
                            .background(if (picked) highlight else ink)
                            .clickable { editor.insert(char) }.padding(vertical = 4.dp),
                            style = style.copy(color = if (picked) ink else Color.White))
                    }
                }
            }
            BasicText(stringResource(R.string.pad_keyboard,
                pad.label(KeyEvent.KEYCODE_BUTTON_A, "A"), pad.label(KeyEvent.KEYCODE_BUTTON_X, "X"),
                pad.label(KeyEvent.KEYCODE_BUTTON_Y, "Y"), pad.label(KeyEvent.KEYCODE_BUTTON_L1, "L"),
                pad.label(KeyEvent.KEYCODE_BUTTON_START, "START"), pad.label(KeyEvent.KEYCODE_BUTTON_B, "B")), Modifier.fillMaxWidth(), style = style.copy(fontSize = 11.sp))
        }
    }
}
