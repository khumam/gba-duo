package com.khumam.gbaduo.library

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.database.Cursor
import android.database.MatrixCursor
import android.net.Uri
import android.provider.DocumentsContract
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

private const val AUTHORITY = "test.card"
private const val DIR = DocumentsContract.Document.MIME_TYPE_DIR

/** A card's folders as a storage provider would list them; [broken] ones fail to list. */
class CardProvider : ContentProvider() {
    class Doc(val name: String, val size: Long = 512, val dir: Boolean = false)

    override fun onCreate() = true

    override fun query(uri: Uri, projection: Array<out String>?, selection: String?, args: Array<out String>?, sort: String?): Cursor {
        val parent = DocumentsContract.getDocumentId(uri)
        if (parent in broken) throw IllegalStateException("cannot list $parent")
        return MatrixCursor(projection!!).apply {
            folders[parent].orEmpty().forEach {
                addRow(arrayOf<Any>("$parent/${it.name}", it.name, if (it.dir) DIR else "application/octet-stream", it.size, 1L))
            }
        }
    }

    override fun getType(uri: Uri): String? = null
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, selection: String?, args: Array<out String>?) = 0
    override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<out String>?) = 0

    companion object {
        val folders = HashMap<String, List<Doc>>()
        val broken = HashSet<String>()
    }
}

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class RomLibraryScanTest {

    private val app = RuntimeEnvironment.getApplication()
    private val tree = DocumentsContract.buildTreeDocumentUri(AUTHORITY, "root")
    private val opens = HashMap<String, Int>()

    @Before
    fun addCardFolder() {
        CardProvider.folders.clear()
        CardProvider.broken.clear()
        Robolectric.setupContentProvider(CardProvider::class.java, AUTHORITY)
        app.getSharedPreferences("library", Context.MODE_PRIVATE).edit()
            .putString("folder_uris", FolderList.encode(listOf(tree.toString()))).commit()
    }

    private fun serve(id: String, bytes: () -> ByteArray) {
        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, id)
        shadowOf(app.contentResolver).registerInputStreamSupplier(uri) {
            opens[id] = (opens[id] ?: 0) + 1
            ByteArrayInputStream(bytes())
        }
    }

    private fun zipOf(entryName: String): ByteArray {
        val out = ByteArrayOutputStream()
        ZipOutputStream(out).use {
            it.putNextEntry(ZipEntry(entryName))
            it.write(ByteArray(512))
        }
        return out.toByteArray()
    }

    private fun scan() = RomLibrary(app).list().map { it.fileName }.sorted()

    @Test
    fun anUnreadableSubfolderKeepsTheOtherGames() {
        CardProvider.folders["root"] = listOf(
            CardProvider.Doc("game.gba"), CardProvider.Doc("psx", dir = true), CardProvider.Doc("more", dir = true),
        )
        CardProvider.folders["root/more"] = listOf(CardProvider.Doc("other.gba"))
        CardProvider.broken += "root/psx"
        serve("root/game.gba") { ByteArray(512) }
        serve("root/more/other.gba") { ByteArray(512) }

        assertEquals(listOf("game.gba", "other.gba"), scan())
    }

    @Test
    fun anArchiveWithoutARomIsOpenedOnlyOnce() {
        CardProvider.folders["root"] = listOf(CardProvider.Doc("disc.zip"))
        serve("root/disc.zip") { zipOf("disc.bin") }

        assertEquals(emptyList<String>(), scan())
        assertEquals(emptyList<String>(), scan())
        assertEquals(1, opens["root/disc.zip"])
    }

    @Test
    fun anArchiveFarBiggerThanAnyRomIsNeverOpened() {
        // Another system's disc in the same card folder: unpacking it to look for a ROM would take minutes.
        CardProvider.folders["root"] = listOf(CardProvider.Doc("disc.zip", size = 500_000_000))
        serve("root/disc.zip") { zipOf("game.gba") }

        assertEquals(emptyList<String>(), scan())
        assertEquals(null, opens["root/disc.zip"])
    }

    @Test
    fun aChangedArchiveIsOpenedAgain() {
        CardProvider.folders["root"] = listOf(CardProvider.Doc("game.zip", size = 100))
        var bytes = zipOf("readme.txt")
        serve("root/game.zip") { bytes }
        assertEquals(emptyList<String>(), scan())

        bytes = zipOf("game.gba")
        CardProvider.folders["root"] = listOf(CardProvider.Doc("game.zip", size = 200))

        assertEquals(listOf("game.zip"), scan())
    }

    @Test
    fun anArchiveThatCouldNotBeReadIsTriedAgain() {
        CardProvider.folders["root"] = listOf(CardProvider.Doc("game.zip"))
        var readable = false
        serve("root/game.zip") { if (readable) zipOf("game.gba") else throw IOException("card busy") }
        assertEquals(emptyList<String>(), scan())

        readable = true

        assertEquals(listOf("game.zip"), scan())
    }

    @Test
    fun aLongScanSavesWhatItHasReadAsItGoes() {
        val names = (1..60).map { "game$it.gba" }
        CardProvider.folders["root"] = names.map { CardProvider.Doc(it) }
        var savedByTheLastRom = 0
        names.forEach { name ->
            serve("root/$name") {
                if (name == names.last()) {
                    val file = File(app.filesDir, "rom_index.json")
                    if (file.exists()) savedByTheLastRom = JSONObject(file.readText()).length()
                }
                ByteArray(512)
            }
        }

        assertEquals(60, scan().size)
        // Leaving the app during the first scan of a big card must not start it over from nothing.
        assertTrue("saved $savedByTheLastRom of 59", savedByTheLastRom >= 25)
    }
}
