package com.khumam.gbaduo.controls

import android.view.KeyEvent.*

/** While paused, only the focus shortcut is active. Never feed pack navigation to the emulator. */
internal class CompanionFocusKeys(scheme: ControlScheme) {
    private val binding = scheme.actions[HotkeyAction.COMPANION]
    private val modifier = scheme.hotkeyButton.takeIf { binding is Binding.WithHotkey }
    private var held = false
    private var used = false

    // Select has no pack action. It takes over a button reserved for a one-key shortcut.
    val displaced = (binding as? Binding.Single)?.keyCode?.takeIf { it in padKeys }

    fun intercept(code: Int) = code in padKeys || code == KEYCODE_BACK || code == KEYCODE_BUTTON_SELECT ||
        code == modifier || code == binding?.keyCode

    fun reset() {
        held = false
        used = false
    }

    /** Returns the logical pad key, or null for a consumed event. */
    fun route(code: Int, down: Boolean, repeat: Int, toggle: () -> Unit): Int? {
        if (code == modifier) {
            // Defer a solo modifier tap. Ignore releases belonging to the combo that opened the pack.
            if (down) {
                if (repeat == 0) held = true
                return null
            }
            val tap = held && !used
            reset()
            return code.takeIf { tap }
        }
        if (!down) return null
        if (held) used = true
        if (code == binding?.keyCode && (binding is Binding.Single || held)) {
            if (repeat == 0) toggle()
            return null
        }
        val key = if (code == KEYCODE_BUTTON_SELECT) displaced ?: code else code
        return key.takeIf { repeat == 0 || it in KEYCODE_DPAD_UP..KEYCODE_DPAD_RIGHT }
    }

    private companion object {
        val padKeys = setOf(KEYCODE_BUTTON_A, KEYCODE_BUTTON_B, KEYCODE_BUTTON_X, KEYCODE_BUTTON_Y,
            KEYCODE_BUTTON_START, KEYCODE_BUTTON_L1, KEYCODE_BUTTON_R1, KEYCODE_DPAD_CENTER,
            KEYCODE_DPAD_LEFT, KEYCODE_DPAD_RIGHT, KEYCODE_DPAD_UP, KEYCODE_DPAD_DOWN, KEYCODE_ENTER, KEYCODE_ESCAPE)
    }
}
