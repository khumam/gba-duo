package com.khumam.gbaduo.library

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayInputStream
import java.io.File

class RomIndexTest {

    private fun tempIndex() = RomIndex(File.createTempFile("rom_index", ".json").apply { delete() })

    @Test
    fun missingEntryIsNull() {
        assertNull(tempIndex().crc32("content://rom", 10, 1))
    }

    @Test
    fun cachedCrcIsReturnedWhileFileUnchanged() {
        val index = tempIndex()
        index.put("content://rom", 10, 1, 0xDEADBEEFL)
        assertEquals(0xDEADBEEFL, index.crc32("content://rom", 10, 1))
    }

    @Test
    fun changedSizeOrTimeInvalidates() {
        val index = tempIndex()
        index.put("content://rom", 10, 1, 123L)
        assertNull(index.crc32("content://rom", 11, 1))
        assertNull(index.crc32("content://rom", 10, 2))
    }

    @Test
    fun headerIsCachedBesideCrcAndSurvivesReload() {
        val file = File.createTempFile("rom_index", ".json").apply { delete() }
        val index = RomIndex(file)
        val header = RomIndex.Header("POKEMON FIRE", "BPRE", Platform.GBA)
        index.put("content://rom", 10, 1, 42L)
        index.putHeader("content://rom", 10, 1, header)
        index.save()
        assertEquals(header, index.header("content://rom", 10, 1))
        assertEquals(42L, index.crc32("content://rom", 10, 1))
        // A second index on the same file (another RomLibrary) sees it too.
        assertEquals(header, RomIndex(file).header("content://rom", 10, 1))
        assertTrue(file.readText().contains("BPRE"))
    }

    @Test
    fun changedFileDropsHeaderAndCrc() {
        val index = tempIndex()
        index.put("content://rom", 10, 1, 42L)
        index.putHeader("content://rom", 10, 1, RomIndex.Header("A", "AAAA", Platform.GBA))
        index.putHeader("content://rom", 10, 2, RomIndex.Header("B", "BBBB", Platform.GBC))
        assertNull(index.crc32("content://rom", 10, 2))
        assertEquals("BBBB", index.header("content://rom", 10, 2)?.gameCode)
        assertNull(index.header("content://rom", 10, 1))
    }

    @Test
    fun crcOnlyEntryHasNoHeader() {
        val index = tempIndex()
        index.put("content://rom", 10, 1, 42L)
        assertNull(index.header("content://rom", 10, 1))
    }

    @Test
    fun retainOnlyDropsMissingRoms() {
        val index = tempIndex()
        index.put("content://a", 10, 1, 1L)
        index.put("content://b", 10, 1, 2L)
        index.retainOnly(setOf("content://a"))
        assertEquals(1L, index.crc32("content://a", 10, 1))
        assertNull(index.crc32("content://b", 10, 1))
    }

    @Test
    fun streamAndArrayCrcAgree() {
        val bytes = ByteArray(200_000) { (it * 31).toByte() }
        assertEquals(RomIndex.crc32Of(bytes), RomIndex.crc32Of(ByteArrayInputStream(bytes)))
        assertEquals(0xCBF43926L, RomIndex.crc32Of("123456789".toByteArray()))
    }
}
