package com.khumam.gbaduo.controls

import android.view.KeyEvent.*
import com.khumam.gbaduo.emu.InputMapper
import com.khumam.gbaduo.emu.KeyResult
import org.junit.Assert.*
import org.junit.Test

class CompanionFocusKeysTest {
    private val action = HotkeyAction.COMPANION
    private var toggles = 0

    private fun CompanionFocusKeys.press(code: Int, down: Boolean = true, repeat: Int = 0) =
        route(code, down, repeat) { toggles++ }

    @Test fun unassignedPreservesPackButtons() {
        val keys = CompanionFocusKeys(ControlScheme.DEFAULT)
        assertNull(keys.displaced)
        for (code in listOf(KEYCODE_BUTTON_X, KEYCODE_BUTTON_B, KEYCODE_BACK, KEYCODE_BUTTON_Y)) {
            assertEquals(code, keys.press(code))
            assertNull(keys.press(code, repeat = 1))
        }
        assertEquals(KEYCODE_DPAD_RIGHT, keys.press(KEYCODE_DPAD_RIGHT, repeat = 1))
        assertEquals(0, toggles)
    }

    @Test fun singleTogglesBothWaysAndSelectReplacesX() {
        val change = ControlScheme.DEFAULT.assignAction(action, Binding.Single(KEYCODE_BUTTON_X)) as Change.Done
        val scheme = ControlSchemeJson.decode(ControlSchemeJson.encode(change.scheme))
        val game = InputMapper(scheme)
        game.onKey(KEYCODE_BUTTON_A, true)
        assertEquals(KeyResult.Action(action), game.onKey(KEYCODE_BUTTON_X, true))
        game.releaseAll()
        val keys = CompanionFocusKeys(scheme)
        assertEquals(KEYCODE_BUTTON_X, keys.displaced)
        assertNull(keys.press(KEYCODE_BUTTON_X, repeat = 1))
        assertNull(keys.press(KEYCODE_BUTTON_X, false))
        assertEquals(KEYCODE_BUTTON_X, keys.press(KEYCODE_BUTTON_SELECT))
        assertNull(keys.press(KEYCODE_BUTTON_X))
        assertEquals(1, toggles)
        assertEquals(KeyResult.Consumed, game.onKey(KEYCODE_BUTTON_X, true, 1))
        assertEquals(KeyResult.Consumed, game.onKey(KEYCODE_BUTTON_X, false))
        assertEquals(0, game.keys())
    }

    @Test fun comboDoesNotTypeOnEntryOrExitAndPreservesSoloActions() {
        val scheme = (ControlScheme.DEFAULT.setHotkeyButton(KEYCODE_BUTTON_A) as Change.Done).scheme
        val bound = (scheme.assignAction(action, Binding.WithHotkey(KEYCODE_BUTTON_X)) as Change.Done).scheme
        val game = InputMapper(bound)
        game.onKey(KEYCODE_BUTTON_A, true)
        assertEquals(KeyResult.Action(action), game.onKey(KEYCODE_BUTTON_X, true))
        game.releaseAll()
        val keys = CompanionFocusKeys(bound)
        assertNull(keys.displaced)
        assertNull(keys.press(KEYCODE_BUTTON_A, false))
        assertEquals(KEYCODE_BUTTON_X, keys.press(KEYCODE_BUTTON_X))
        assertNull(keys.press(KEYCODE_BUTTON_A))
        assertEquals(KEYCODE_BUTTON_A, keys.press(KEYCODE_BUTTON_A, false))
        assertNull(keys.press(KEYCODE_BUTTON_A))
        keys.reset()
        assertEquals(KEYCODE_BUTTON_X, keys.press(KEYCODE_BUTTON_X))
        assertNull(keys.press(KEYCODE_BUTTON_A))
        assertNull(keys.press(KEYCODE_BUTTON_X))
        assertNull(keys.press(KEYCODE_BUTTON_A, false))
        assertEquals(1, toggles)
    }
}
