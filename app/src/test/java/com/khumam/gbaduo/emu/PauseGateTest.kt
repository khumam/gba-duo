package com.khumam.gbaduo.emu

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Hardcore: pausing over and over must not work as slow motion, so a pause may have to wait a few frames. */
class PauseGateTest {

    private var allowed = true
    private var asked = 0
    private val gate = PauseGate { asked++; allowed }

    @Test
    fun aRefusedPauseWaitsUntilAllowed() {
        allowed = false
        assertFalse(gate.pauseNow(requested = true))
        assertFalse(gate.pauseNow(requested = true))
        allowed = true
        assertTrue(gate.pauseNow(requested = true))
    }

    @Test
    fun asksOncePerPause() {
        repeat(5) { assertTrue(gate.pauseNow(requested = true)) }
        assertEquals(1, asked)
    }

    @Test
    fun theNextPauseAsksAgain() {
        assertTrue(gate.pauseNow(requested = true))
        assertFalse(gate.pauseNow(requested = false))
        allowed = false
        assertFalse(gate.pauseNow(requested = true))
    }

    @Test
    fun neverAsksWhileTheGameRuns() {
        repeat(3) { assertFalse(gate.pauseNow(requested = false)) }
        assertEquals(0, asked)
    }
}
