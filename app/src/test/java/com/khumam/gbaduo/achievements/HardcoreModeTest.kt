package com.khumam.gbaduo.achievements

import com.khumam.gbaduo.companion.PackManifest
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class HardcoreModeTest {

    private fun pack(permissions: String) = PackManifest.parse(
        """{"formatVersion":3,"id":"p","name":"P","match":{"gameCode":["BZME"]},$permissions "tickHz":4}""",
    )

    @Test
    fun hardcoreBlocksAPackThatMayWriteToTheGame() {
        val writer = pack(""""permissions":["memory-write"],""")
        assertTrue(HardcoreMode.blocks(writer, hardcore = true))
        assertFalse(HardcoreMode.blocks(writer, hardcore = false))
    }

    @Test
    fun aReadOnlyPackStaysInHardcore() {
        assertFalse(HardcoreMode.blocks(pack(""), hardcore = true))
    }

    @Test
    fun unlocksStaySoftcoreUntilRetroAchievementsApprovesTheApp() {
        assertFalse(HardcoreMode.unlocksAsHardcore(hardcore = true, approved = false))
        assertTrue(HardcoreMode.unlocksAsHardcore(hardcore = true, approved = true))
        assertFalse(HardcoreMode.unlocksAsHardcore(hardcore = false, approved = true))
    }
}
