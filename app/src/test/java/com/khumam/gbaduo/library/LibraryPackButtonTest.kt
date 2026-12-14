package com.khumam.gbaduo.library

import android.app.Activity
import android.content.ContentProvider
import android.content.Intent
import android.content.ContentValues
import android.content.Context
import android.database.Cursor
import android.database.MatrixCursor
import android.hardware.display.DisplayManager
import android.net.Uri
import android.os.Looper
import android.provider.DocumentsContract
import android.view.Display
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import com.khumam.gbaduo.achievements.HardcoreMode
import com.khumam.gbaduo.storage.GameStorage
import com.khumam.gbaduo.companion.ui.CompanionShelfActivity
import com.khumam.gbaduo.player.PixelMenuDialog
import com.khumam.gbaduo.settings.PackCatalogActivity
import org.junit.Assert.assertEquals
import org.junit.After
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog
import org.robolectric.shadows.ShadowDisplayManager
import org.robolectric.shadows.ShadowToast
import org.robolectric.shadow.api.Shadow
import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.zip.CRC32

private const val AUTHORITY = "test.roms"

/** A library folder holding one GBA ROM, without a real storage provider behind it. */
class OneRomProvider : ContentProvider() {
    override fun onCreate() = true

    override fun query(uri: Uri, projection: Array<out String>?, selection: String?, args: Array<out String>?, sort: String?): Cursor {
        gate?.await(30, TimeUnit.SECONDS)
        return MatrixCursor(projection!!).apply { addRow(arrayOf<Any>("root/game.gba", "game.gba", "application/octet-stream", 512L, 1L)) }
    }

    override fun getType(uri: Uri): String? = null
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, selection: String?, args: Array<out String>?) = 0
    override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<out String>?) = 0

    companion object {
        /** While set, listing the folder waits on it: a scan of a slow card that is still running. */
        @Volatile var gate: CountDownLatch? = null
    }
}

/** The Companion pack button (controller Y) must always answer with something the player can see. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w960dp-h540dp-land-mdpi")
class LibraryPackButtonTest {

    private val app = RuntimeEnvironment.getApplication()
    private val tree = DocumentsContract.buildTreeDocumentUri(AUTHORITY, "root")
    private val rom = DocumentsContract.buildDocumentUriUsingTree(tree, "root/game.gba")
    private var reads = 0

    @Before
    fun addRomFolder() {
        Robolectric.setupContentProvider(OneRomProvider::class.java, AUTHORITY)
        app.getSharedPreferences("library", Context.MODE_PRIVATE).edit()
            .putString("folder_uris", FolderList.encode(listOf(tree.toString()))).commit()
        // Keep the catalog check off the network.
        app.getSharedPreferences("library", Context.MODE_PRIVATE).edit()
            .putStringSet("pack_catalog_game_codes", emptySet()).putLong("pack_catalog_checked_at", System.currentTimeMillis()).commit()
    }

    private fun romReadable(readable: Boolean, bytes: ByteArray = ByteArray(512)) {
        shadowOf(app.contentResolver).registerInputStreamSupplier(rom) {
            reads++
            // The first read is the header for the shelf; later ones are the checksum behind the button.
            if (!readable && reads > 1) throw IOException("card removed")
            ByteArrayInputStream(bytes)
        }
    }

    /** Robolectric can add a display but not mark it as a presentation one or turn it off, so edit its DisplayInfo. */
    private fun addSecondScreen(state: Int) {
        val id = ShadowDisplayManager.addDisplay("w640dp-h480dp-land-mdpi")
        val global = Class.forName("android.hardware.display.DisplayManagerGlobal").getMethod("getInstance").invoke(null)!!
        val info = global.javaClass.getMethod("getDisplayInfo", Int::class.javaPrimitiveType).invoke(global, id)!!
        info.javaClass.getField("flags").setInt(info, Display.FLAG_PRESENTATION)
        info.javaClass.getField("state").setInt(info, state)
        info.javaClass.getField("type").setInt(info, 1) // Display.TYPE_INTERNAL, as the Thor's second screen is
        val shadow = Shadow.extract<Any>(global)
        shadow.javaClass.getDeclaredMethod("changeDisplay", Int::class.javaPrimitiveType, info.javaClass)
            .apply { isAccessible = true }.invoke(shadow, id, info)
        val presentation = app.getSystemService(DisplayManager::class.java)
            .getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)
        assertEquals(listOf(id), presentation.map { it.displayId })
    }

    private fun pressPackButton(check: (LibraryActivity) -> Unit) {
        Robolectric.buildActivity(LibraryActivity::class.java).use { controller ->
            val activity = controller.setup().get()
            await { reads > 0 && activity.gameShown() }
            while (shadowOf(activity).nextStartedActivity != null) Unit
            activity.pressY()
            check(activity)
        }
    }

    private fun LibraryActivity.pressY() {
        onKeyDown(KeyEvent.KEYCODE_BUTTON_Y, KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BUTTON_Y))
    }

    private fun LibraryActivity.gameShown() =
        findViewById<android.widget.TextView>(com.khumam.gbaduo.R.id.file_name).text.toString() == "game.gba"

    private fun await(done: () -> Boolean) {
        repeat(200) {
            shadowOf(Looper.getMainLooper()).idle()
            if (done()) return
            Thread.sleep(10)
        }
        throw AssertionError("Timed out")
    }

    @After
    fun letTheScanGo() {
        OneRomProvider.gate?.countDown()
        OneRomProvider.gate = null
    }

    @Test
    fun aRunningFolderScanDoesNotHoldBackTheButton() {
        romReadable(true)
        Robolectric.buildActivity(LibraryActivity::class.java).use { controller ->
            val activity = controller.setup().get()
            await { reads > 0 && activity.gameShown() }
            OneRomProvider.gate = CountDownLatch(1)
            controller.pause().resume() // back on the library: it scans again, and the card is slow
            activity.pressY()
            await { ShadowDialog.getLatestDialog() is PixelMenuDialog }
            letTheScanGo()
        }
    }

    @Test
    fun oneScreenOpensThePackDialog() {
        romReadable(true)
        pressPackButton { await { ShadowDialog.getLatestDialog() is PixelMenuDialog } }
    }

    @Test
    fun aSecondScreenThatIsOnGetsThePacks() {
        romReadable(true)
        addSecondScreen(Display.STATE_ON)
        pressPackButton { activity ->
            var started: android.content.Intent? = null
            await { shadowOf(activity).nextStartedActivity?.also { started = it } != null }
            assertEquals(CompanionShelfActivity::class.java.name, started!!.component!!.className)
        }
    }

    @Test
    fun aSecondScreenThatIsOffFallsBackToTheDialog() {
        romReadable(true)
        addSecondScreen(Display.STATE_OFF)
        pressPackButton { await { ShadowDialog.getLatestDialog() is PixelMenuDialog } }
    }

    private fun View.textViews(): List<TextView> = when (this) {
        is TextView -> listOf(this)
        is ViewGroup -> (0 until childCount).flatMap { getChildAt(it).textViews() }
        else -> emptyList()
    }

    /** Opens the pack dialog of a BZME game in hardcore, with a pack that writes to it installed. */
    private fun inHardcoreDialog(check: (LibraryActivity, List<TextView>, GameStorage) -> Unit) {
        val rom = ByteArray(512).also { "BZME".toByteArray().copyInto(it, 0xAC) }
        File(app.filesDir, "packs/write-pack").apply { mkdirs() }.resolve("manifest.json").writeText(
            """{"formatVersion":3,"id":"write-pack","name":"Write Pack","match":{"gameCode":["BZME"]},"permissions":["memory-write"]}""",
        )
        HardcoreMode.setEnabled(app, true)
        romReadable(true, rom)
        pressPackButton { activity ->
            await { ShadowDialog.getLatestDialog() is PixelMenuDialog }
            val rows = ShadowDialog.getLatestDialog().window!!.decorView.textViews()
            val crc = CRC32().apply { update(rom) }.value
            check(activity, rows, GameStorage.forGame(app.filesDir, Platform.GBA, "game.gba", "BZME", crc))
        }
    }

    @Test
    fun hardcoreDoesNotTakeAPackThatCanChangeTheGame() = inHardcoreDialog { _, rows, storage ->
        rows.single { "Write Pack" in it.text }.performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertNull(storage.packId)
        assertNotNull(ShadowToast.getLatestToast())
    }

    @Test
    fun hardcoreDoesNotTakeSuchAPackFromTheWebEither() = inHardcoreDialog { activity, rows, storage ->
        rows.single { it.text.toString() == app.getString(com.khumam.gbaduo.R.string.pack_web_get) }.performClick()
        shadowOf(Looper.getMainLooper()).idle()
        val started = shadowOf(activity).nextStartedActivityForResult.intent
        shadowOf(activity).receiveResult(started, Activity.RESULT_OK, Intent().putExtra(PackCatalogActivity.EXTRA_PACK_ID, "write-pack"))
        assertNull(storage.packId)
        assertNotNull(ShadowToast.getLatestToast())
    }

    @Test
    fun anUnreadableRomSaysSoWithTwoScreens() {
        romReadable(false)
        addSecondScreen(Display.STATE_ON)
        pressPackButton {
            await { ShadowToast.getLatestToast() != null }
            assertNotNull(ShadowToast.getTextOfLatestToast())
        }
    }
}
