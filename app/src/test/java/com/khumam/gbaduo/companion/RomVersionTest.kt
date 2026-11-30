package com.khumam.gbaduo.companion

import org.junit.Assert.assertEquals
import org.junit.Test

class RomVersionTest {

    private val bus = mapOf(0x080000BCL to 1, 0x014CL to 2)
    private val read8: (Long) -> Int = { bus[it] ?: 0 }

    @Test
    fun gbaReadsTheGbaHeader() {
        assertEquals(1, RomVersion.of("BPRE", read8))
    }

    @Test
    fun gbAndGbcReadTheGbHeader() {
        assertEquals(2, RomVersion.of("DMG-????", read8))
        assertEquals(2, RomVersion.of("CGB-BXTJ", read8))
    }

    @Test
    fun onlyTheLowByteCounts() {
        assertEquals(0xFF, RomVersion.of("BPRE") { -1 })
    }
}
