package com.khumam.gbaduo.player

import com.khumam.gbaduo.storage.GameStorage
import com.khumam.gbaduo.storage.StateFiles
import java.io.File

/** Save state slots, stored in the game's folder: `<game dir>/states/slot<N>.ss`. */
class SaveStates(private val storage: GameStorage) {

    fun slotPath(slot: Int): String = storage.ensureDirs().stateFile(slot).absolutePath

    fun slotExists(slot: Int): Boolean = storage.stateFile(slot).exists()

    fun slotModified(slot: Int): Long = storage.stateFile(slot).lastModified()

    fun backup(slot: Int): File? = StateFiles.backup(storage.stateFile(slot)).takeIf { it.isFile }
    val autoBackup get() = StateFiles.backup(storage.autoState).takeIf { it.isFile }
    val sessionPack get() = storage.sessionPackState.takeIf { it.isFile }

    /** The state written when the game was last left, if there is one. */
    val auto: File? get() = storage.autoState.takeIf { it.exists() }

    /** The state made just before a companion pack first changed the game, if there is one. */
    val beforePackWrite: File? get() = storage.beforePackWriteState.takeIf { it.exists() }
}
