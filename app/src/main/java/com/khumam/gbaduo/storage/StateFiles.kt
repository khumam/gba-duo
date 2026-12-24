package com.khumam.gbaduo.storage

import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardCopyOption.REPLACE_EXISTING

/** No wrapper or new header: both the live slot and its local backup are raw mGBA states. */
internal object StateFiles {
    fun backup(file: File) = File(file.parentFile, file.name + ".bak")

    fun write(file: File, bytes: ByteArray?, keepPrevious: Boolean = false): Boolean {
        if (bytes == null || bytes.isEmpty()) return false
        return try {
            val dir = file.absoluteFile.parentFile ?: return false
            if (!dir.isDirectory && !dir.mkdirs()) return false
            val temp = File.createTempFile("state-", ".tmp", dir)
            try {
                temp.outputStream().use { out ->
                    out.write(bytes)
                    out.fd.sync()
                }
                if (keepPrevious && file.isFile && file.length() > 0) {
                    val old = File.createTempFile("backup-", ".tmp", dir)
                    try {
                        file.inputStream().use { input ->
                            old.outputStream().use { out ->
                                if (input.copyTo(out) != file.length()) return false
                                out.fd.sync()
                            }
                        }
                        Files.move(old.toPath(), backup(file).toPath(), ATOMIC_MOVE, REPLACE_EXISTING)
                    } finally {
                        old.delete()
                    }
                }
                Files.move(temp.toPath(), file.toPath(), ATOMIC_MOVE, REPLACE_EXISTING)
                true
            } finally {
                temp.delete()
            }
        } catch (_: IOException) {
            false
        } catch (_: SecurityException) {
            false
        }
    }
}
