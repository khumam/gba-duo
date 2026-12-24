package com.khumam.gbaduo.companion.ui

import android.view.KeyEvent.*
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.unit.IntSize
import com.khumam.gbaduo.companion.LayoutParser
import com.khumam.gbaduo.companion.tree.CompanionTree
import org.junit.Assert.*
import org.junit.Test

class CompanionPadTest {
    private fun tree(json: String) = CompanionTree(LayoutParser.parse(json), emptyList(), emptyList()) { null }

    @Test fun arrowsSelectByPositionAndRevealRows() {
        val t = tree("""{"type":"column","children":[
            {"type":"text","text":"A","onClick":{"set":{"pick":"a"}}},
            {"type":"text","text":"B","onClick":{"set":{"pick":"b"}}},
            {"type":"text","text":"C","onClick":{"set":{"pick":"c"}}}]}""")
        val (a,b,c) = t.root.children
        val pad = CompanionPad { false }
        pad.enter()
        var revealed = 0
        pad.place(b, Offset(120f,10f)) {}
        pad.place(a, Offset(10f,10f)) {}
        pad.place(c, Offset(10f,180f)) { revealed++ }
        pad.key(KEYCODE_DPAD_DOWN)
        assertSame(a, pad.selected)
        pad.key(KEYCODE_DPAD_RIGHT)
        assertSame(b, pad.selected)
        pad.key(KEYCODE_DPAD_LEFT)
        pad.key(KEYCODE_DPAD_DOWN)
        assertEquals(1, revealed)
        pad.key(KEYCODE_BUTTON_A)
        assertEquals("c", t.ui["pick"])
        pad.remove(c)
        assertNull(pad.selected)
        pad.leave()
        assertFalse(pad.key(KEYCODE_BUTTON_A))
    }

    @Test fun keyboardHonorsLengthAndSubmitsTheBoundValue() {
        val t = tree("""{"type":"input","state":"name","maxLength":3,"onSubmit":{"set":{"submitted":"{text}"}}}""")
        t.update(emptyMap<String, Any>())
        val pad = CompanionPad { false }
        pad.enter()
        pad.place(t.root, Offset.Zero) {}
        for (key in listOf(KEYCODE_BUTTON_A, KEYCODE_BUTTON_Y, KEYCODE_BUTTON_A, KEYCODE_BUTTON_L1,
            KEYCODE_DPAD_RIGHT, KEYCODE_BUTTON_A, KEYCODE_BUTTON_A)) pad.key(key)
        assertEquals("A B", t.root.input!!.text)
        pad.key(KEYCODE_BUTTON_X)
        pad.key(KEYCODE_BUTTON_START)
        assertEquals("A ", t.ui["submitted"])
        assertNull(pad.editor)
        assertFalse(pad.key(KEYCODE_BUTTON_B))
    }

    @Test fun dragCapturesPayloadAndSupportsCancelAndDrop() {
        val t = tree("""{"type":"column","children":[
            {"type":"box","drag":{"name":"apple"}},
            {"type":"box","onDrop":{"set":{"moved":"{drag.name}"}}}]}""")
        t.update(emptyMap<String, Any>())
        val (from, to) = t.root.children
        val pad = CompanionPad { false }.apply { enter() }
        pad.place(from, Offset.Zero, t) {}
        pad.place(to, Offset(0f, 90f), t) {}
        pad.key(KEYCODE_BUTTON_X)
        assertSame(from, pad.source)
        pad.key(KEYCODE_DPAD_DOWN)
        pad.key(KEYCODE_BUTTON_B)
        assertNull(pad.source)
        assertNull(t.ui["moved"])
        pad.key(KEYCODE_DPAD_UP)
        pad.key(KEYCODE_BUTTON_X)
        pad.key(KEYCODE_DPAD_DOWN)
        pad.key(KEYCODE_BUTTON_A)
        assertEquals("apple", t.ui["moved"])
        assertNull(pad.source)
    }

    @Test fun zoomAndPanUseTheSameStateAsTouch() {
        val t = tree("""{"type":"box","zoom":{"min":1,"max":2,"state":"mapZoom"}}""")
        t.update(emptyMap<String, Any>())
        val zoom = t.root.zoom!!
        zoom.size = IntSize(200, 100)
        val pad = CompanionPad { false }.apply { enter() }
        pad.place(t.root, Offset.Zero, t) {}
        pad.key(KEYCODE_BUTTON_R1)
        assertEquals(1.25f, (t.ui["mapZoom"] as Number).toFloat())
        val old = zoom.offset
        pad.key(KEYCODE_BUTTON_Y)
        pad.key(KEYCODE_DPAD_RIGHT)
        assertTrue(zoom.offset.x < old.x)
        pad.key(KEYCODE_BUTTON_B)
        assertFalse(pad.panning)
        pad.key(KEYCODE_BUTTON_L1)
        assertEquals(1f, zoom.scale)
        assertEquals(Offset.Zero, zoom.offset)
    }

    @Test fun scrollWithoutAnyButtons() {
        val t = tree("""{"type":"column","children":[]}""")
        val pad = CompanionPad { false }.apply { enter() }
        var position = 0
        pad.place(t.root, Offset.Zero, t, scroll = { position += it }) {}
        pad.key(KEYCODE_BUTTON_R1)
        pad.key(KEYCODE_DPAD_DOWN)
        assertEquals(2, position)
        pad.key(KEYCODE_BUTTON_L1)
        pad.key(KEYCODE_DPAD_UP)
        assertEquals(0, position)
    }
}
