package com.khumam.gbaduo.settings

import android.app.AlertDialog
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.view.View
import android.widget.Toast
import android.view.ViewGroup
import android.widget.TextView
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.AchievementList
import com.khumam.gbaduo.achievements.HardcoreMode
import com.khumam.gbaduo.achievements.RetroAchievements
import com.khumam.gbaduo.emu.ColorCorrection
import com.khumam.gbaduo.emu.ColorSettings
import com.khumam.gbaduo.emu.ShaderChoice
import com.khumam.gbaduo.emu.ShaderPreset
import com.khumam.gbaduo.emu.ShaderSettings
import com.khumam.gbaduo.library.RomEntry
import com.khumam.gbaduo.library.RomLibrary
import com.khumam.gbaduo.library.RomPatch
import com.khumam.gbaduo.library.ui.Pixel
import com.khumam.gbaduo.storage.GameSettings
import com.khumam.gbaduo.storage.GameSettingsKeys
import com.khumam.gbaduo.storage.SaveFolder
import com.khumam.gbaduo.storage.SaveImport
import com.khumam.gbaduo.storage.SaveLibrary
import java.io.File
import java.util.concurrent.Executors

/**
 * Library > Game settings: options that belong to one game, kept in its `settings.json`.
 * The shader (Off follows the app-wide default), the color correction, the cover (its options are on the Cover page), its
 * achievements as last played and loading a save; later options are one more row.
 */
class GameSettingsActivity : PixelPage() {

    private lateinit var settings: GameSettings
    private lateinit var shaderSummary: TextView
    private lateinit var colorSummary: TextView
    private lateinit var coverSummary: TextView
    private lateinit var cheatsCard: View
    private lateinit var cheatsSummary: TextView
    private lateinit var achievementsCard: View
    private lateinit var achievementsSummary: TextView
    private var stopHardcoreObserver: (() -> Unit)? = null
    private val io = Executors.newSingleThreadExecutor()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val dir = intent.getStringExtra(EXTRA_GAME_DIR)
        if (dir == null) {
            finish()
            return
        }
        settings = GameSettings(File(dir, "settings.json"))
        page(getString(R.string.game_settings), listOf("▲ ▼" to getString(R.string.hint_choose), "A" to getString(R.string.hint_pick), "B" to getString(R.string.hint_back)))

        content.addView(
            hud(listOf(intent.getStringExtra(EXTRA_PLATFORM).orEmpty() to intent.getStringExtra(EXTRA_TITLE).orEmpty())),
            spaced(0, ViewGroup.LayoutParams.WRAP_CONTENT),
        )
        val (shaderCard, summary) = menuCard(R.drawable.ic_settings, Pixel.YELLOW, getString(R.string.game_settings_shader), "") { chooseShader() }
        shaderSummary = summary
        colorSummary = menuCard(R.drawable.ic_settings, Pixel.MINT, getString(R.string.color_title), "") { chooseColor() }.second
        render()

        coverSummary = menuCard(R.drawable.ic_settings, Pixel.PINK, getString(R.string.game_settings_artwork), "") { openCover() }.second
        renderCover()

        val (cheats, cheatsText) = menuCard(R.drawable.ic_settings, Pixel.MINT, getString(R.string.cheats_title), "") {
            if (!HardcoreMode.enabled(this)) startActivity(Intent(this, CheatsActivity::class.java).putExtras(intent))
        }
        cheatsCard = cheats
        cheatsSummary = cheatsText
        renderCheats(HardcoreMode.enabled(this))

        RetroAchievements.init(this)   // whose list to show
        val (achievements, achievementsText) = menuCard(R.drawable.ic_settings, Pixel.YELLOW, getString(R.string.achievements_title), "") {
            startActivity(Intent(this, AchievementsActivity::class.java).putExtras(intent))
        }
        achievementsCard = achievements
        achievementsSummary = achievementsText
        renderAchievements()

        content.addView(label(getString(R.string.game_settings_patch)), spaced(24))
        menuCard(R.drawable.ic_folders, Pixel.YELLOW, getString(R.string.patch_apply), getString(R.string.patch_apply_desc)) { pickPatch() }

        content.addView(label(getString(R.string.game_settings_save)), spaced(24))
        menuCard(R.drawable.ic_save, Pixel.CORAL, getString(R.string.save_load), getString(R.string.save_load_desc)) { pickSave() }
        focusFirst(shaderCard)
    }

    override fun onStart() {
        super.onStart()
        if (!::cheatsCard.isInitialized) return
        stopHardcoreObserver = HardcoreMode.observe(this, ::renderCheats)
        renderCheats(HardcoreMode.enabled(this))
    }

    override fun onStop() {
        stopHardcoreObserver?.invoke()
        stopHardcoreObserver = null
        super.onStop()
    }

    private fun renderCheats(hardcore: Boolean) {
        setCardOn(cheatsCard, !hardcore)
        cheatsSummary.setText(if (hardcore) R.string.cheats_hardcore else R.string.cheats_game_settings)
    }

    private fun setCardOn(card: View, on: Boolean) {
        card.isEnabled = on
        card.isClickable = on
        card.isFocusable = on
        card.alpha = if (on) 1f else 0.65f
    }

    /** What was recorded the last time this game was played, by the account in use now. */
    private fun savedAchievements(): AchievementList? = intent.getStringExtra(EXTRA_GAME_DIR)?.let {
        AchievementList.load(File(it, AchievementList.FILE_NAME), RetroAchievements.storedUsername)
    }

    private fun renderAchievements() {
        val list = savedAchievements()
        // A ROM with a notice has nothing to count, but the page still has something to say.
        setCardOn(achievementsCard, list != null && (list.items.isNotEmpty() || list.notice != null))
        achievementsSummary.text = when {
            list == null -> getString(R.string.achievements_none)
            list.items.isEmpty() -> list.notice?.title ?: getString(R.string.ra_no_achievements)
            else -> getString(R.string.achievements_summary, list.unlocked, list.items.size, list.earnedPoints, list.points)
        }
    }

    override fun onResume() {
        super.onResume()
        if (::settings.isInitialized) {
            renderAchievements()   // the account may have changed
            renderCover()   // the Cover page may have changed the cover
            render()        // the Shader page may have changed this game's shader
        }
    }

    private fun renderCover() {
        coverSummary.text = CoverActivity.state(this, settings, intent.getStringExtra(EXTRA_PLATFORM_ID), intent.getLongExtra(EXTRA_CRC, 0))
    }

    /** The cover options, on their own page (same extras). */
    private fun openCover() {
        startActivity(Intent(this, CoverActivity::class.java).putExtras(intent))
    }

    private fun pickPatch() {
        if (intent.getStringExtra(EXTRA_ROM_URI) == null) return
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }
        startActivityForResult(intent, REQUEST_PICK_PATCH)
    }

    /** Reads the patch and writes the patched copy beside the ROM, off the main thread. */
    private fun applyPatch(uri: Uri) {
        val romUri = intent.getStringExtra(EXTRA_ROM_URI)?.let(Uri::parse) ?: return
        val fileName = intent.getStringExtra(EXTRA_FILE_NAME) ?: return
        val patchName = queryName(uri) ?: uri.lastPathSegment.orEmpty()
        if (!RomPatch.isPatchFileName(patchName)) {
            Toast.makeText(this, R.string.patch_not_a_patch, Toast.LENGTH_LONG).show()
            return
        }
        Toast.makeText(this, R.string.patch_working, Toast.LENGTH_SHORT).show()
        io.execute {
            val message = runCatching {
                val patch = contentResolver.openInputStream(uri)?.use { it.readBytes() } ?: error("unreadable")
                val library = RomLibrary(this)
                val entry = RomEntry(romUri, fileName, "", "")
                getString(R.string.patch_done, library.createPatchedCopy(entry, patchName, patch))
            }.getOrElse { e ->
                when ((e as? RomPatch.PatchException)?.reason) {
                    RomPatch.Reason.WRONG_ROM -> getString(R.string.patch_wrong_rom)
                    RomPatch.Reason.CORRUPT -> getString(R.string.patch_corrupt)
                    RomPatch.Reason.UNSUPPORTED -> getString(R.string.patch_not_a_patch)
                    null -> getString(R.string.patch_failed, e.message ?: e.javaClass.simpleName)
                }
            }
            runOnUiThread { if (!isDestroyed) Toast.makeText(this, message, Toast.LENGTH_LONG).show() }
        }
    }

    private fun queryName(uri: Uri): String? = runCatching {
        contentResolver.query(uri, arrayOf(android.provider.OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0) else null
        }
    }.getOrNull()

    private fun pickSave() {
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }
        startActivityForResult(intent, REQUEST_PICK_SAVE)
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        if (requestCode == REQUEST_PICK_PATCH) { applyPatch(uri); return }
        if (requestCode != REQUEST_PICK_SAVE) return
        io.execute {
            val bytes = runCatching {
                contentResolver.openInputStream(uri)?.use(SaveImport::readCapped)
            }.getOrNull()
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                if (bytes == null || !SaveImport.isValid(bytes)) {
                    Toast.makeText(this, R.string.save_load_invalid, Toast.LENGTH_LONG).show()
                } else {
                    confirmLoadSave(bytes)
                }
            }
        }
    }

    private fun confirmLoadSave(bytes: ByteArray) {
        val where = if (SaveFolder.uri(this) != null) R.string.save_load_confirm_folder else R.string.save_load_confirm_device
        AlertDialog.Builder(this)
            .setTitle(R.string.save_load)
            .setMessage(getString(R.string.save_load_confirm, getString(where)))
            .setPositiveButton(android.R.string.ok) { _, _ -> loadSave(bytes) }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun loadSave(bytes: ByteArray) {
        val gameDir = File(intent.getStringExtra(EXTRA_GAME_DIR) ?: return)
        io.execute {
            val folder: Uri? = SaveFolder.uri(this)
            val root = folder?.let { runCatching { SaveFolder.open(this) }.getOrNull() }
            val remote = root?.let { runCatching { SaveLibrary.gameDir(it, gameDir.parentFile?.name.orEmpty(), gameDir.name, create = true) }.getOrNull() }
            val result = SaveImport.import(gameDir, bytes, remote, folder?.toString().orEmpty())
            // A save folder is set but can't be reached: the device's copy is replaced and goes out later.
            val folderMissed = folder != null && remote == null
            runOnUiThread {
                if (isDestroyed) return@runOnUiThread
                val message = when {
                    result is SaveImport.Result.Failed -> getString(R.string.save_load_failed, result.error)
                    result is SaveImport.Result.Done && (folderMissed || !result.synced) -> getString(R.string.save_load_done_unsynced)
                    else -> getString(R.string.save_load_done)
                }
                Toast.makeText(this, message, Toast.LENGTH_LONG).show()
            }
        }
    }

    override fun onDestroy() {
        io.shutdownNow()
        super.onDestroy()
    }

    /** This game's own shader; Off (or none saved) means it follows the app-wide default. */
    private fun picked() = ShaderChoice.parse(settings.getString(GameSettingsKeys.SHADER))

    /** Off reads as "Default (X)", since an Off game uses the app-wide shader. */
    private fun label(choice: ShaderChoice) =
        if (choice == ShaderChoice.OFF) getString(R.string.shader_follow_default, ShaderSettings.default(this).displayName)
        else choice.displayName

    private fun render() {
        shaderSummary.text = label(picked())
        colorSummary.text = colorLabel(pickedColor())
    }

    private fun pickedColor() = ColorCorrection.byId(settings.getString(GameSettingsKeys.COLOR))

    private fun colorLabel(correction: ColorCorrection) =
        if (correction == ColorCorrection.OFF) getString(R.string.shader_follow_default, ColorSettings.default(this).displayName)
        else correction.displayName

    private fun chooseColor() {
        val options = ColorCorrection.entries
        AlertDialog.Builder(this)
            .setTitle(R.string.color_title)
            .setSingleChoiceItems(options.map(::colorLabel).toTypedArray(), options.indexOf(pickedColor())) { dialog, which ->
                settings.put(GameSettingsKeys.COLOR, options[which].takeIf { it != ColorCorrection.OFF }?.id)
                render()
                dialog.dismiss()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    /** This game's shader, on the Shader page; what it saves is read back when this page shows again. */
    private fun chooseShader() {
        startActivity(Intent(this, ShaderActivity::class.java).putExtra(ShaderActivity.EXTRA_GAME_DIR, intent.getStringExtra(EXTRA_GAME_DIR)))
    }

    companion object {
        private const val REQUEST_PICK_SAVE = 1
        private const val REQUEST_PICK_PATCH = 2
        const val EXTRA_ROM_URI = "rom_uri"
        const val EXTRA_GAME_DIR = "game_dir"
        const val EXTRA_TITLE = "title"
        const val EXTRA_PLATFORM = "platform"
        const val EXTRA_PLATFORM_ID = "platform_id"
        const val EXTRA_FILE_NAME = "file_name"
        const val EXTRA_CODE = "code"
        const val EXTRA_CRC = "crc"
    }
}
