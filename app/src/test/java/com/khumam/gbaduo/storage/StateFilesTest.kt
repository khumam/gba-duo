package com.khumam.gbaduo.storage

import com.khumam.gbaduo.library.Platform
import com.khumam.gbaduo.player.SaveStates
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class StateFilesTest {
    @get:Rule val folder = TemporaryFolder()

    @Test fun migrationAndOverwritePreserveTheOriginalBytes() {
        val root = folder.root
        val storage = GameStorage.forGame(root, Platform.GBA, "Test", "ABCD", 42)
        val original = byteArrayOf(0, 1, 2, -1)
        File(root, "saves").mkdirs()
        File(root, "saves/Test.sav").writeBytes(original)
        File(root, "states/0000002a").mkdirs()
        File(root, "states/0000002a/slot1.ss").writeBytes(original)
        LegacyMigration.migrate(root, "Test.gba", 42, storage)
        val states = SaveStates(storage)
        val slot = File(states.slotPath(1))
        assertArrayEquals(original, slot.readBytes())
        val replacement = byteArrayOf(8, 9, 10)
        assertTrue(StateFiles.write(slot, replacement, keepPrevious = true))
        assertArrayEquals(replacement, slot.readBytes())
        assertArrayEquals(original, states.backup(1)!!.readBytes())
        assertArrayEquals(original, storage.saveFile.readBytes())
        assertFalse(slot.parentFile!!.listFiles()!!.any { it.extension == "tmp" })
    }

    @Test fun failedSerializationAndBlockedBackupLeaveTheSlotIntact() {
        val target = folder.newFile("slot1.ss").apply { writeText("good") }
        assertFalse(StateFiles.write(target, null, true))
        assertFalse(StateFiles.write(target, byteArrayOf(), true))
        StateFiles.backup(target).mkdir()
        assertFalse(StateFiles.write(target, byteArrayOf(5), true))
        assertEquals("good", target.readText())
        assertFalse(folder.root.listFiles()!!.any { it.extension == "tmp" })
    }

    @Test fun rememberedGrantKeepsOriginalAndUsesFreshSessionState() {
        val storage = GameStorage.forGame(folder.root, Platform.GBC, "Test", "ABCD", 1).ensureDirs()
        assertEquals(storage.beforePackWriteState, storage.safetyTarget())
        storage.beforePackWriteState.writeText("original")
        assertTrue(StateFiles.write(storage.safetyTarget(), byteArrayOf(3)))
        assertEquals("original", storage.beforePackWriteState.readText())
        assertArrayEquals(byteArrayOf(3), SaveStates(storage).sessionPack!!.readBytes())
    }
}
