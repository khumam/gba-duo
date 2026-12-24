package com.khumam.gbaduo.storage

import com.khumam.gbaduo.library.Platform
import java.io.IOException
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class SessionWriteConsentTest {
    @get:Rule val root = TemporaryFolder()

    @Test fun failedDenialOverridesOldAllowAcrossResumeAndRetries() {
        var full = true
        var disk = true
        val consent = SessionWriteConsent({ disk }) {
            if (full) throw IOException("full")
            disk = it
        }
        assertEquals(true, consent.current())
        val obsolete = consent.prepareGrant()
        assertFalse(consent.deny())
        assertTrue(disk)
        assertFalse(consent.retryDenial())
        assertEquals(false, consent.current())
        assertThrows(IllegalStateException::class.java) { obsolete() }
        assertThrows(IOException::class.java) { consent.prepareGrant()() }
        assertEquals(false, consent.current())
        full = false
        assertTrue(consent.retryDenial())
        assertFalse(disk)
        consent.prepareGrant()()
        assertEquals(true, consent.current())
    }

    @Test fun updatedPackRequiresConsentAndKeepsOriginalRecoveryPoint() {
        val game = GameStorage.forGame(root.root, Platform.GBA, "Test", "ABCD", 42).ensureDirs()
        game.setWriteConsent("pack", true, "old")
        assertTrue(StateFiles.write(game.safetyTarget(), byteArrayOf(1)))
        val consent = SessionWriteConsent({ game.writeConsent("pack", "new") }) {
            game.setWriteConsent("pack", it, "new")
        }
        assertNull(consent.current())
        val allow = consent.prepareGrant()
        assertTrue(StateFiles.write(game.safetyTarget(), byteArrayOf(2)))
        allow()
        assertEquals(true, consent.current())
        assertArrayEquals(byteArrayOf(1), game.beforePackWriteState.readBytes())
        assertArrayEquals(byteArrayOf(2), game.sessionPackState.readBytes())
    }
}
