package com.khumam.gbaduo.companion

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class CompanionSnapshotTest {

    private val manifest = PackManifest.parse(
        """
        {
          "id": "test-pack",
          "name": "Test Pack",
          "version": "1.0.0",
          "formatVersion": 1,
          "match": { "gameCode": ["BPRE"] },
          "layout": "layout.json",
          "values": { "money": { "addr": "0x02000000", "type": "u16" } }
        }
        """.trimIndent(),
    )

    private val memory = object : MemoryReader {
        override fun u8(addr: Long) = 7
        override fun u16(addr: Long) = 1234
        override fun u32(addr: Long) = 99L
    }

    @Test
    fun `unsupported ROM gives only the reason and the pack id`() {
        val values = CompanionSnapshot.build(manifest, memory, 10, scriptLoaded = false, unsupported = "needs Rev 0")
        assertEquals(
            mapOf(CompanionSnapshot.UNSUPPORTED_KEY to "needs Rev 0", CompanionSnapshot.UNSUPPORTED_PACK_KEY to "test-pack"),
            values,
        )
    }

    @Test
    fun `gather then finish equals build`() {
        val built = CompanionSnapshot.build(manifest, memory, 10, scriptLoaded = false)
        val gathered = CompanionSnapshot.gather(manifest, memory, 10, scriptLoaded = false).finish()
        assertEquals(built, gathered)
    }

    @Test
    fun `finish merges the script's table on top`() {
        val pending = CompanionSnapshot.Pending(mutableMapOf("money" to 1234L, "_frameCounter" to 10L), """{"money": 5, "name": "Red"}""")
        val values = pending.finish()
        assertEquals(5L, (values["money"] as Number).toLong())
        assertEquals("Red", values["name"])
        assertEquals(10L, values["_frameCounter"])
        assertFalse("_scriptError" in values)
    }

    @Test
    fun `finish with a result that isn't a table marks a script error`() {
        val values = CompanionSnapshot.Pending(mutableMapOf("money" to 1234L), "not json").finish()
        assertTrue("_scriptError" in values)
        assertEquals(1234L, values["money"])
    }

    @Test
    fun `supported ROM has no unsupported key`() {
        val values = CompanionSnapshot.build(manifest, memory, 10, scriptLoaded = false)
        assertFalse(CompanionSnapshot.UNSUPPORTED_KEY in values)
        assertTrue(CompanionSnapshot.FRAME_COUNTER_KEY in values)
    }
}
