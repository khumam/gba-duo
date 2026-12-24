package com.khumam.gbaduo.library

import android.content.ContentResolver
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import androidx.documentfile.provider.DocumentFile
import com.khumam.gbaduo.storage.LegacyMigration
import com.khumam.gbaduo.storage.SaveFolder
import java.io.File

data class RomEntry(
    val uri: Uri?,
    val fileName: String,
    val title: String,
    val gameCode: String,
    val platform: Platform = Platform.GBA,
    val size: Long = 0,
    val lastModified: Long = 0,
) {
    // A document opened directly and the same document under a SAF tree share a key.
    val libraryKey: String = uri?.let(::documentKey) ?: fileName

    /** Pre-GameStorage save name; still used to find old saves to migrate. */
    fun saveFileName(): String = LegacyMigration.legacySaveName(fileName)

    companion object {
        fun documentKey(uri: Uri): String {
            if (uri.scheme == ContentResolver.SCHEME_CONTENT) {
                val authority = uri.authority ?: return uri.toString()
                val id = try {
                    DocumentsContract.getDocumentId(uri)
                } catch (_: IllegalArgumentException) {
                    null // Other content providers have no SAF document ID.
                }
                if (id != null) return DocumentsContract.buildDocumentUri(authority, id).toString()
            }
            return uri.toString()
        }

        /** [header] should be [RomHeader.SIZE] bytes of the ROM's start (shorter still parses GBA). */
        fun fromHeader(fileName: String, header: ByteArray, uri: Uri? = null): RomEntry {
            val parsed = RomHeader.parse(fileName, header)
            return RomEntry(uri, fileName, parsed.title, parsed.gameCode, parsed.platform)
        }
    }
}

/** A library folder as shown in "Manage folders". */
data class LibraryFolder(val uri: Uri, val name: String)

/**
 * Lists `.gba`/`.gb`/`.gbc` files, and `.zip`s holding one, in every user-picked
 * folder (each scanned through its subfolders, up to [MAX_DEPTH] deep) via the Storage Access Framework. [list]
 * does blocking I/O: call it off the main thread.
 */
class RomLibrary(private val context: Context) {

    private val prefs = context.getSharedPreferences("library", Context.MODE_PRIVATE)
    private val index = RomIndex(File(context.filesDir, "rom_index.json"))

    var folders: List<Uri>
        get() {
            val stored = prefs.getString(KEY_FOLDERS, null)
            val folders = FolderList.decode(stored, prefs.getString(KEY_LEGACY_FOLDER, null))
            if (stored == null && folders.isNotEmpty()) {
                // One-time move of the single folder older versions stored.
                prefs.edit().putString(KEY_FOLDERS, FolderList.encode(folders)).remove(KEY_LEGACY_FOLDER).apply()
            }
            return folders.map(Uri::parse)
        }
        private set(value) = prefs.edit().putString(KEY_FOLDERS, FolderList.encode(value.map(Uri::toString))).apply()

    fun addFolder(uri: Uri) {
        folders = FolderList.add(folders.map(Uri::toString), uri.toString()).map(Uri::parse)
    }

    fun removeFolder(uri: Uri) {
        folders = FolderList.remove(folders.map(Uri::toString), uri.toString()).map(Uri::parse)
        // The same folder may also be the save folder, which needs the grant to stay.
        if (uri == SaveFolder.uri(context)) return
        runCatching {
            context.contentResolver.releasePersistableUriPermission(
                uri,
                Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION,
            )
        }
    }

    fun describeFolders(): List<LibraryFolder> = folders.map { uri ->
        val name = runCatching { DocumentFile.fromTreeUri(context, uri)?.name }.getOrNull()
        LibraryFolder(uri, name ?: uri.lastPathSegment ?: uri.toString())
    }

    /**
     * One children query per folder (name, type, size and time come back together), and a ROM is
     * opened only when [index] has no header for its current size and time: a revisit reads no ROMs.
     */
    fun list(): List<RomEntry> {
        val resolver = context.contentResolver
        var complete = true
        val files = folders.flatMap { tree ->
            runCatching { collectRomFiles(resolver, tree) { complete = false } }.getOrElse { complete = false; emptyList() }
        }.distinctBy { RomEntry.documentKey(it.uri) }
        val entries = files.withIndex().mapNotNull { (i, file) ->
            // A first scan of a big card is slow: keep what is read, in case the player leaves before it ends.
            if (i % SAVE_EVERY == SAVE_EVERY - 1) index.save()
            readEntry(resolver, file)
        }.sortedBy { it.title.lowercase() }
        // An unreadable folder (SD card out) keeps its cache for when it's back.
        if (complete) index.retainOnly(files.mapTo(HashSet()) { it.uri.toString() })
        index.save()
        return entries
    }

    /** Blocking (reads the whole ROM on a cache miss): call off the main thread. */
    fun crc32(entry: RomEntry): Long? {
        val uri = entry.uri ?: return null
        val key = uri.toString()
        index.crc32(key, entry.size, entry.lastModified)?.let { return it }
        val crc = context.contentResolver.openInputStream(uri)?.use { RomArchive.crc32(entry.fileName, it) } ?: return null
        index.put(key, entry.size, entry.lastModified, crc)
        return crc
    }

    /** The CRC32 if already known; never reads the ROM. Cheap enough for the library shelf. */
    fun cachedCrc32(entry: RomEntry): Long? =
        entry.uri?.let { index.crc32(it.toString(), entry.size, entry.lastModified) }

    /**
     * Writes the ROM [entry] with [patch] applied as a new file beside it, which the library then lists as its own
     * game (own saves, since its CRC32 differs). The original isn't touched. Blocking: call off the main thread.
     * Throws [RomPatch.PatchException] for a patch that doesn't fit, [java.io.IOException] for anything else.
     */
    fun createPatchedCopy(entry: RomEntry, patchName: String, patch: ByteArray): String {
        val uri = entry.uri ?: throw java.io.IOException("No file for ${entry.fileName}")
        val rom = context.contentResolver.openInputStream(uri)?.use { RomArchive.readRom(entry.fileName, it) }
            ?: throw java.io.IOException("Could not read ${entry.fileName}")
        val patched = RomPatch.apply(rom.bytes, patch, patchName)
        val folder = parentFolder(uri) ?: throw java.io.IOException("Could not find the folder of ${entry.fileName}")
        val name = patchedName(rom.fileName, patchName)
        folder.findFile(name)?.delete()
        val file = folder.createFile("application/octet-stream", name) ?: throw java.io.IOException("Could not create $name")
        context.contentResolver.openOutputStream(file.uri, "wt")?.use { it.write(patched) }
            ?: throw java.io.IOException("Could not write $name")
        return file.name ?: name
    }

    /** The library folder (or subfolder) that holds [uri]. */
    private fun parentFolder(uri: Uri, ): DocumentFile? {
        fun search(dir: DocumentFile, depth: Int): DocumentFile? {
            val children = dir.listFiles()
            if (children.any { it.uri == uri }) return dir
            if (depth >= MAX_DEPTH) return null
            return children.filter { it.isDirectory && it.name?.startsWith(".") == false }.firstNotNullOfOrNull { search(it, depth + 1) }
        }
        return folders.firstNotNullOfOrNull { tree ->
            runCatching { DocumentFile.fromTreeUri(context, tree)?.let { search(it, 0) } }.getOrNull()
        }
    }

    /** A library file as its folder's children query describes it. */
    private class RomFile(val uri: Uri, val name: String, val size: Long, val lastModified: Long)

    /** The files of [tree]. Throws when the folder itself can't be listed; [onSkipped] when only a subfolder can't. */
    private fun collectRomFiles(resolver: ContentResolver, tree: Uri, onSkipped: () -> Unit): List<RomFile> {
        val out = ArrayList<RomFile>()
        fun walk(docId: String, depth: Int) {
            val children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, docId)
            val subfolders = ArrayList<String>()
            resolver.query(children, CHILD_COLUMNS, null, null, null)?.use { c ->
                while (c.moveToNext()) {
                    val id = c.getString(0) ?: continue
                    val name = c.getString(1) ?: continue
                    if (c.getString(2) == DocumentsContract.Document.MIME_TYPE_DIR) {
                        // Hidden folders (.Trash, .thumbnails...) never hold the player's ROMs.
                        if (!name.startsWith(".")) subfolders += id
                    } else if (RomArchive.isLibraryFileName(name)) {
                        val size = if (c.isNull(3)) 0 else c.getLong(3)
                        val modified = if (c.isNull(4)) 0 else c.getLong(4)
                        out += RomFile(DocumentsContract.buildDocumentUriUsingTree(tree, id), name, size, modified)
                    }
                }
            } ?: throw java.io.IOException("Could not list $docId")
            if (depth < MAX_DEPTH) subfolders.forEach { runCatching { walk(it, depth + 1) }.onFailure { onSkipped() } }
        }
        walk(DocumentsContract.getTreeDocumentId(tree), 0)
        return out
    }

    private fun readEntry(resolver: ContentResolver, file: RomFile): RomEntry? {
        val key = file.uri.toString()
        val header = index.header(key, file.size, file.lastModified) ?: run {
            // For a zip, the header (and the platform fallback) come from the ROM inside;
            // a zip without a ROM isn't listed, nor opened again until it changes (a card of other
            // systems' zips would be unpacked on every visit).
            if (RomArchive.tooBigForARom(file.name, file.size) || index.holdsNoRom(key, file.size, file.lastModified)) return null
            var opened = false
            val read = runCatching {
                resolver.openInputStream(file.uri)?.use { opened = true; RomArchive.readHeader(file.name, it) }
            }
            val rom = read.getOrNull() ?: run {
                // A file that failed to read is tried again; one read through with no ROM in it is not.
                if (opened && read.isSuccess) index.putNoRom(key, file.size, file.lastModified)
                return null
            }
            val parsed = RomEntry.fromHeader(rom.fileName, rom.bytes)
            RomIndex.Header(parsed.title, parsed.gameCode, parsed.platform)
                .also { index.putHeader(key, file.size, file.lastModified, it) }
        }
        return RomEntry(file.uri, file.name, header.title, header.gameCode, header.platform, file.size, file.lastModified)
    }

    companion object {
        /** "Game.gba" patched with "Hack.ips" is "Game [Hack].gba". */
        fun patchedName(romFileName: String, patchName: String): String {
            val ext = romFileName.substringAfterLast('.', "gba")
            val game = romFileName.substringBeforeLast('.')
            val patch = patchName.substringBeforeLast('.')
            return "$game [$patch].$ext".replace(Regex("[\\\\/:*?\"<>|]"), "_")
        }

        /** How many folders deep a library folder is scanned; a guard against runaway trees. */
        private const val MAX_DEPTH = 8
        /** How many files a scan reads between writes of what it has learned. */
        private const val SAVE_EVERY = 25
        private const val KEY_FOLDERS = "folder_uris"
        private const val KEY_LEGACY_FOLDER = "folder_uri"
        private val CHILD_COLUMNS = arrayOf(
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE,
            DocumentsContract.Document.COLUMN_SIZE,
            DocumentsContract.Document.COLUMN_LAST_MODIFIED,
        )
    }
}
