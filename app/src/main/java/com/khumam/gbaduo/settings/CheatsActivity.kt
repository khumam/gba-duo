package com.khumam.gbaduo.settings

import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.os.Bundle
import android.text.InputType
import android.util.Log
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.ArrayAdapter
import android.widget.CheckedTextView
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.TextView
import android.widget.Toast
import androidx.core.widget.doAfterTextChanged
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.HardcoreMode
import com.khumam.gbaduo.cheats.ActiveCheat
import com.khumam.gbaduo.cheats.CheatCatalog
import com.khumam.gbaduo.cheats.CheatCatalogEntry
import com.khumam.gbaduo.cheats.CheatCode
import com.khumam.gbaduo.cheats.CheatList
import com.khumam.gbaduo.cheats.CheatSelection
import com.khumam.gbaduo.cheats.GameCheats
import com.khumam.gbaduo.library.Platform
import com.khumam.gbaduo.library.artwork.UrlHttp
import com.khumam.gbaduo.library.ui.Fonts
import com.khumam.gbaduo.library.ui.Pixel
import com.khumam.gbaduo.library.ui.PixelBoxDrawable
import com.khumam.gbaduo.library.ui.PixelButton
import com.khumam.gbaduo.player.PixelMenuDialog
import java.io.File
import java.util.concurrent.Executors

/** Cheats selected here belong to the ROM's game directory and are applied the next time it starts. */
class CheatsActivity : PixelPage() {
    private lateinit var platform: Platform
    private lateinit var catalog: CheatCatalog
    private lateinit var store: GameCheats
    private lateinit var browse: View
    private lateinit var browseSummary: TextView
    private var activationGeneration = 0L
    private var selection = CheatSelection()
    private var draft: Draft? = null
    private var working = false
    private var configuration: Configuration? = null
    private var codeList: ListView? = null
    private var saveButton: PixelButton? = null
    private var picker: PixelMenuDialog? = null
    private var stopHardcoreObserver: (() -> Unit)? = null
    private val io = Executors.newSingleThreadExecutor()
    private val crc by lazy { CheatCatalog.crcTag(intent.getLongExtra(GameSettingsActivity.EXTRA_CRC, 0)) }
    private val gameTitle by lazy { intent.getStringExtra(GameSettingsActivity.EXTRA_TITLE).orEmpty() }

    private class Configuration(val file: String, val title: String, val list: CheatList, val checked: MutableSet<Int>, var query: String) {
        fun selected() = list.codes.filter { it.index in checked }
    }

    private data class Draft(val checked: Set<CheatCode>, val query: String)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        activationGeneration = HardcoreMode.cheatAccess(this).generation
        if (closeIfCheatsUnavailable()) return
        val gameDir = intent.getStringExtra(GameSettingsActivity.EXTRA_GAME_DIR)
        val gamePlatform = Platform.byId(intent.getStringExtra(GameSettingsActivity.EXTRA_PLATFORM_ID))
        if (gameDir == null || gamePlatform == null) {
            finish()
            return
        }
        platform = gamePlatform
        store = GameCheats(File(gameDir), activationGeneration)
        catalog = CheatCatalog(UrlHttp(), File(cacheDir, "cheats"))
        selection = store.selection()
        showOverview()
        val saved = savedInstanceState?.takeIf { it.getLong(GENERATION) == activationGeneration }
        saved?.getString(FILE)?.takeIf { it == selection.list?.file }?.let { file ->
            loadFile(file, saved.getString(TITLE, file), saved.getIntArray(CHECKED), saved.getString(QUERY, ""))
        }
    }

    override fun onStart() {
        super.onStart()
        if (isFinishing || closeIfCheatsUnavailable()) return
        stopHardcoreObserver = HardcoreMode.observe(this) { closeIfCheatsUnavailable() }
    }

    override fun onStop() {
        stopHardcoreObserver?.invoke()
        stopHardcoreObserver = null
        super.onStop()
    }

    private fun canEditCheats(access: HardcoreMode.CheatAccess): Boolean = !access.blocked && access.generation == activationGeneration

    private fun closeIfCheatsUnavailable(): Boolean {
        val access = HardcoreMode.cheatAccess(this)
        if (canEditCheats(access)) return false
        if (!isFinishing) {
            picker?.dismiss()
            Toast.makeText(this, if (access.blocked) R.string.cheats_hardcore else R.string.cheats_activation_reset, Toast.LENGTH_SHORT).show()
            finish()
        }
        return true
    }

    private fun showOverview() {
        configuration = null
        codeList = null
        saveButton = null
        page(getString(R.string.cheats_title), listOf("▲ ▼" to getString(R.string.hint_choose), "A" to getString(R.string.hint_open), "B" to getString(R.string.hint_back)))
        content.addView(hud(listOf(platform.label to gameTitle)), spaced(0, ViewGroup.LayoutParams.WRAP_CONTENT))
        val (card, summary) = menuCard(R.drawable.ic_folders, Pixel.MINT, getString(R.string.cheats_browse),
            getString(R.string.cheats_browse_summary), ::browseCatalog)
        browse = card
        browseSummary = summary
        selection.list?.let { list ->
            content.addView(label(getString(R.string.cheats_list)), spaced(16))
            menuCard(R.drawable.ic_settings, Pixel.MINT, list.title, getString(R.string.cheats_configure)) {
                loadFile(list.file, list.title)
            }
        }
        note(getString(R.string.cheats_next_launch))
        focusFirst(browse)
    }

    private fun browseCatalog() = work(R.string.cheats_load_failed, { catalog.index(platform) }) { entries ->
        val sorted = entries.sortedWith(compareBy<CheatCatalogEntry> {
            when {
                it.matches(crc) -> 0
                gameTitle.isNotBlank() && (it.title.startsWith(gameTitle, ignoreCase = true) || gameTitle.startsWith(it.title, ignoreCase = true)) -> 1
                else -> 2
            }
        }.thenBy { it.title.lowercase() }.thenBy { it.file })
        if (sorted.isEmpty()) {
            Toast.makeText(this, R.string.cheats_catalog_empty, Toast.LENGTH_LONG).show()
        } else {
            val rows = sorted.map { entry ->
                val title = if (entry.matches(crc)) getString(R.string.cheats_match_label, entry.displayName) else entry.displayName
                title to { openFile(entry) }
            }
            showPicker(PixelMenuDialog(this, getString(R.string.cheats_browse), rows)
                .withMessage(getString(if (sorted.first().matches(crc)) R.string.cheats_match_hint else R.string.cheats_manual_hint))
                .withSearch(getString(R.string.cheats_search), getString(R.string.cheats_search_empty)))
        }
    }

    private fun openFile(entry: CheatCatalogEntry) {
        if (closeIfCheatsUnavailable()) return
        if (entry.crc32s.isNotEmpty() && !entry.matches(crc)) {
            showPicker(PixelMenuDialog(this, entry.displayName, listOf(
                getString(R.string.cheats_open_list) to { loadFile(entry.file, entry.displayName) },
                getString(android.R.string.cancel) to {},
            ), focusIndex = 1).withMessage(getString(R.string.cheats_crc_mismatch)))
        } else {
            loadFile(entry.file, entry.displayName)
        }
    }

    private fun showPicker(dialog: PixelMenuDialog) {
        if (closeIfCheatsUnavailable()) return
        picker = dialog
        dialog.setOnDismissListener { if (picker === dialog) picker = null }
        dialog.show()
    }

    private fun loadFile(file: String, title: String, checked: IntArray? = null, query: String = "") =
        work(R.string.cheats_load_failed, {
            val list = catalog.codes(platform, file)
            check(canEditCheats(HardcoreMode.cheatAccess(this))) { "Cheat access changed" }
            if (list.codes.isEmpty()) null else list to store.openList(file, title)
        }) { result ->
            if (result == null) {
                Toast.makeText(this, R.string.cheats_no_supported, Toast.LENGTH_LONG).show()
            } else {
                val (list, stored) = result
                if (selection.list?.file != file) draft = null
                selection = stored
                val chosen = draft?.checked ?: enabledCodes()
                val selected = checked?.toMutableSet() ?: list.codes.filter { it in chosen }.mapTo(mutableSetOf()) { it.index }
                showConfiguration(Configuration(file, title, list, selected, if (checked == null) draft?.query.orEmpty() else query))
            }
        }

    private fun showConfiguration(config: Configuration) {
        configuration = config
        val save = compactButton(getString(R.string.cheats_save), Pixel.YELLOW) { saveConfiguration(config) }
        saveButton = save
        editorPage(getString(R.string.cheats_title), listOf(save)).setOnClickListener { leaveConfiguration() }
        content.setPadding(content.paddingLeft, dp(6), content.paddingRight, dp(10))
        content.addView(TextView(this).apply {
            text = config.title
            typeface = Fonts.body(this@CheatsActivity, 700)
            textSize = 17f
            setTextColor(Pixel.ON_INK)
            isAccessibilityHeading = true
        }, spaced(0))
        if (config.list.unsupported > 0) note(getString(R.string.cheats_unsupported, config.list.unsupported), top = 4)
        val search = EditText(this).apply {
            hint = getString(R.string.cheats_search_codes)
            setText(config.query)
            inputType = InputType.TYPE_CLASS_TEXT
            typeface = Fonts.body(this@CheatsActivity)
            textSize = 14f
            setSingleLine(true)
            setTextColor(Pixel.ON_INK)
            setHintTextColor(Pixel.ON_INK_SOFT)
            setPadding(dp(12), dp(6), dp(12), dp(6))
            minHeight = dp(40)
            background = PixelBoxDrawable(this@CheatsActivity, Pixel.INK_SOFT, shadowDp = 0f, borderDp = 2f,
                border = Pixel.PURPLE, focusedBorder = Pixel.PINK)
        }
        content.addView(search, spaced(8))
        val adapter = object : ArrayAdapter<CheatCode>(this, android.R.layout.simple_list_item_multiple_choice) {
            override fun getView(position: Int, recycled: View?, parent: ViewGroup): View {
                val row = super.getView(position, recycled, parent) as CheckedTextView
                if (recycled == null) {
                    row.typeface = Fonts.body(this@CheatsActivity, 600)
                    row.textSize = 15f
                    row.setTextColor(Pixel.ON_INK)
                    row.checkMarkTintList = ColorStateList.valueOf(Pixel.YELLOW)
                }
                row.text = getItem(position)?.name
                return row
            }
        }
        val list = ListView(this).apply {
            this.adapter = adapter
            choiceMode = ListView.CHOICE_MODE_MULTIPLE
            selector = ColorDrawable(Pixel.PURPLE)
            divider = ColorDrawable(Pixel.PURPLE_DARK)
            dividerHeight = dp(1)
        }
        codeList = list
        val results = FrameLayout(this).apply {
            val empty = TextView(this@CheatsActivity).apply {
                setText(R.string.cheats_search_empty)
                gravity = Gravity.CENTER
                setTextColor(Pixel.ON_INK_SOFT)
            }
            addView(list, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            addView(empty, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            list.emptyView = empty
        }
        content.addView(results, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f).apply { topMargin = dp(8) })
        fun filter() {
            val query = config.query.trim()
            val visible = if (query.isBlank()) config.list.codes else config.list.codes.filter { it.name.contains(query, ignoreCase = true) }
            list.clearChoices()
            adapter.setNotifyOnChange(false)
            adapter.clear()
            adapter.addAll(visible)
            adapter.notifyDataSetChanged()
            visible.forEachIndexed { i, code -> if (code.index in config.checked) list.setItemChecked(i, true) }
        }
        filter()
        search.doAfterTextChanged { config.query = it.toString(); filter() }
        list.setOnItemClickListener { _, _, position, _ ->
            val code = adapter.getItem(position) ?: return@setOnItemClickListener
            if (list.isItemChecked(position)) config.checked.add(code.index) else config.checked.remove(code.index)
            refreshActions()
        }
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE or WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN)
        focusFirst(list)
        refreshActions()
    }

    private fun saveConfiguration(config: Configuration) {
        val selected = config.selected()
        work(R.string.cheats_save_failed, { store.select(config.file, selected) }) {
            selection = selection.copy(active = it)
            refreshActions()
            Toast.makeText(this, R.string.cheats_saved, Toast.LENGTH_SHORT).show()
        }
    }

    private fun leaveConfiguration() {
        if (working) return
        configuration?.let { draft = Draft(it.selected().toSet(), it.query) }
        showOverview()
    }

    private fun refreshActions() {
        val config = configuration
        if (config == null) {
            browse.isEnabled = !working
            browseSummary.setText(if (working) R.string.cheats_loading else R.string.cheats_browse_summary)
        } else {
            val canSave = !working && config.selected().toSet() != enabledCodes()
            saveButton?.apply {
                isEnabled = canSave
                alpha = if (canSave) 1f else 0.55f
            }
        }
    }

    private fun enabledCodes() = selection.active.mapTo(hashSetOf(), ActiveCheat::code)

    private fun <T> work(errorMessage: Int, task: () -> T, done: (T) -> Unit) {
        if (closeIfCheatsUnavailable() || working) return
        working = true
        refreshActions()
        io.execute {
            val result = runCatching {
                check(canEditCheats(HardcoreMode.cheatAccess(this))) { "Cheat access changed" }
                task()
            }
            runOnUiThread {
                if (isDestroyed || isFinishing || closeIfCheatsUnavailable()) return@runOnUiThread
                working = false
                refreshActions()
                result.onSuccess(done).onFailure {
                    Log.w("GBADuoCheats", "Cheat action failed", it)
                    Toast.makeText(this, errorMessage, Toast.LENGTH_LONG).show()
                }
            }
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val list = codeList
        if (list != null && event.action == KeyEvent.ACTION_DOWN && event.repeatCount == 0) {
            if (event.keyCode == KeyEvent.KEYCODE_BUTTON_B) {
                leaveConfiguration()
                return true
            }
            val position = list.selectedItemPosition
            if (event.keyCode == KeyEvent.KEYCODE_BUTTON_A && list.hasFocus() && position >= 0) {
                return list.performItemClick(list.selectedView, position, list.getItemIdAtPosition(position))
            }
        }
        return super.dispatchKeyEvent(event)
    }

    @Deprecated("Android Back callback")
    override fun onBackPressed() {
        if (configuration != null) leaveConfiguration() else super.onBackPressed()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        configuration?.let {
            outState.putLong(GENERATION, activationGeneration)
            outState.putString(FILE, it.file)
            outState.putString(TITLE, it.title)
            outState.putIntArray(CHECKED, it.checked.toIntArray())
            outState.putString(QUERY, it.query)
        }
        super.onSaveInstanceState(outState)
    }

    override fun onDestroy() {
        picker?.dismiss()
        io.shutdownNow()
        super.onDestroy()
    }

    private companion object {
        const val GENERATION = "generation"
        const val FILE = "file"
        const val TITLE = "title"
        const val CHECKED = "checked"
        const val QUERY = "query"
    }
}
