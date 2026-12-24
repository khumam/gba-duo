package com.khumam.gbaduo.emu

import com.khumam.gbaduo.emu.EmuThread.WriteAccess
import org.junit.Assert.*
import org.junit.Test

class PackWriteGuardTest {
    @Test fun failedBackupOrPreferenceNeverEnablesWrites() {
        val guard = PackWriteGuard()
        for (throws in listOf(false, true)) {
            guard.request(WriteAccess.ALLOWED) { if (throws) error("disk full") else false }
            assertFalse(GameScriptAccess.mayWrite(guard.access))
            var callbacks = 0
            guard.resolve { assertFalse(it); callbacks++ }
            guard.resolve { fail("must not retry every frame") }
            assertEquals(1, callbacks)
            assertEquals(WriteAccess.NONE, guard.access)
        }
    }

    @Test fun grantIsPublishedOnlyAfterBackupAndCanBeRevokedWhilePending() {
        val guard = PackWriteGuard()
        guard.request(WriteAccess.ALLOWED) {
            assertFalse(GameScriptAccess.mayWrite(guard.access))
            guard.request(WriteAccess.NONE)
            true
        }
        guard.resolve { fail("obsolete grant") }
        assertEquals(WriteAccess.NONE, guard.access)
        guard.request(WriteAccess.ALLOWED) { true }
        guard.resolve { assertTrue(it) }
        assertTrue(GameScriptAccess.mayWrite(guard.access))
        assertFalse(GameScriptAccess.mayWrite(GameScriptAccess.effective(guard.access, true)))
    }
}
