package com.khumam.gbaduo.player

import android.app.Activity
import android.app.ActivityOptions
import android.app.AlertDialog
import android.content.Intent
import android.hardware.display.DisplayManager
import android.net.Uri
import android.os.Bundle
import android.os.SystemClock
import android.util.Log
import android.view.Display
import android.view.KeyEvent
import android.content.Context
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.Toast
import java.util.concurrent.atomic.AtomicReference
import com.khumam.gbaduo.R
import com.khumam.gbaduo.companion.android.CompanionOverlay
import com.khumam.gbaduo.achievements.AchievementPopups
import com.khumam.gbaduo.achievements.HardcoreMode
import com.khumam.gbaduo.achievements.RetroAchievements
import com.khumam.gbaduo.companion.WideControl
import com.khumam.gbaduo.companion.AmbientControl
import com.khumam.gbaduo.companion.WritePermission
import com.khumam.gbaduo.companion.WritePermissionControl
import com.khumam.gbaduo.companion.WideMode
import com.khumam.gbaduo.companion.CompanionActivity
import com.khumam.gbaduo.companion.CompanionBlankView
import com.khumam.gbaduo.companion.CompanionMode
import com.khumam.gbaduo.companion.CompanionController
import com.khumam.gbaduo.companion.CompanionPlacement
import com.khumam.gbaduo.companion.CompanionPresentation
import com.khumam.gbaduo.companion.CompanionSettings
import com.khumam.gbaduo.companion.PackFingerprint
import com.khumam.gbaduo.companion.PackManifest
import com.khumam.gbaduo.companion.PackStore
import com.khumam.gbaduo.emu.AspectSettings
import com.khumam.gbaduo.emu.AudioOut
import com.khumam.gbaduo.emu.ColorSettings
import com.khumam.gbaduo.emu.EmuThread
import com.khumam.gbaduo.emu.GameView
import com.khumam.gbaduo.controls.CompanionFocusKeys
import com.khumam.gbaduo.controls.KeyNames
import com.khumam.gbaduo.emu.InputMapper
import com.khumam.gbaduo.emu.PerfOverlaySettings
import com.khumam.gbaduo.emu.ScaleSettings
import com.khumam.gbaduo.emu.ShaderChoice
import com.khumam.gbaduo.emu.ShaderSettings
import com.khumam.gbaduo.emu.TiltShiftSettings
import com.khumam.gbaduo.library.GameTitle
import com.khumam.gbaduo.library.GameMarksStore
import com.khumam.gbaduo.library.RomEntry
import com.khumam.gbaduo.library.RomArchive
import com.khumam.gbaduo.library.RomHeader
import com.khumam.gbaduo.library.RomIndex
import com.khumam.gbaduo.controls.ControlPrefs
import com.khumam.gbaduo.controls.TouchControlsSettings
import com.khumam.gbaduo.controls.HotkeyAction
import com.khumam.gbaduo.emu.KeyResult
import com.khumam.gbaduo.storage.GameSettingsKeys
import com.khumam.gbaduo.storage.GameStorage
import com.khumam.gbaduo.storage.SessionWriteConsent
import com.khumam.gbaduo.storage.LegacyMigration
import com.khumam.gbaduo.storage.SaveMirror
import com.khumam.gbaduo.storage.SaveSyncBusy
import java.io.File
import java.lang.ref.WeakReference
import java.util.concurrent.Executors

class PlayerActivity : Activity() {

    private lateinit var input: InputMapper
    private lateinit var focusKeys: CompanionFocusKeys

    /** Read once as the game starts; see [HardcoreMode]. */
    private val hardcore by lazy { HardcoreMode.enabled(this) }
    private lateinit var emu: EmuThread
    private var stopHardcoreObserver: (() -> Unit)? = null
    private var quickMenu: QuickMenu? = null
    private var hotkeys: HotkeyActions? = null
    private var playerNotes: PlayerNotes? = null
    private var companionScreen: CompanionController? = null
    private var companionPresentation: CompanionPresentation? = null
    private var companionActivity: CompanionActivity.Session? = null

    /** The companion over the game (no second screen, or Settings asks for it); null when it has a screen of its own. */
    private var companionOverlay: CompanionOverlay? = null
    private var resumed = false
    private var achievementPopups: AchievementPopups? = null
    private var saveMirror: SaveMirror? = null
    private var perfOverlay: PerfOverlayView? = null
    private var touchController: TouchControllerView? = null

    /**
     * Whether this is Android's top resumed activity: the one on the top focused display,
     * which is where controller key events go. Not the same as [hasWindowFocus], which is
     * per display: the game keeps window focus on its own screen even while key events
     * go to the other one.
     */
    private var topResumed = false

    /** This game's shader, from its `settings.json`; Off until the player picks one. */
    private var savedShader: ShaderChoice = ShaderChoice.OFF

    private lateinit var consent: SessionWriteConsent
    /** Only one permission dialog may be visible at a time. */
    private var consentDialog: AlertDialog? = null

    /** Works out the pack's permission button again (Settings may have changed while the player was away); null without a pack. */
    private var refreshWritePermission: (() -> Unit)? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.decorView.systemUiVisibility = (
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE or
                View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION or
                View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or
                View.SYSTEM_UI_FLAG_FULLSCREEN
            )
        setContentView(R.layout.activity_player)
        // RetroAchievements: logs in with the stored token (if any) and shows popups over the game.
        RetroAchievements.init(this)
        achievementPopups = AchievementPopups(findViewById(android.R.id.content) as android.widget.FrameLayout, hardcore).also { it.attach() }

        val romUriString = intent.getStringExtra(EXTRA_ROM_URI)
        val romFileName = intent.getStringExtra(EXTRA_ROM_FILE_NAME)
        if (romUriString == null || romFileName == null) {
            finish()
            return
        }

        // The JNI core is process-wide. Close a replaced player before queuing the next load.
        current?.get()?.let { previous ->
            previous.stopSession()
            previous.finish()
        }
        current = WeakReference(this)
        sessionQueue.execute {
            if (stopped) return@execute
            val result = runCatching { prepareGame(romUriString, romFileName) }
                .onFailure { Log.w("PlayerActivity", "Could not prepare game", it) }
            runOnUiThread {
                if (stopped || isDestroyed || isFinishing) return@runOnUiThread
                if (result.exceptionOrNull() is SaveSyncBusy) {
                    Toast.makeText(this, R.string.save_sync_busy, Toast.LENGTH_LONG).show()
                    finish()
                    return@runOnUiThread
                }
                val prepared = result.getOrNull() ?: return@runOnUiThread loadFailed(romFileName)
                startGame(prepared, RomEntry.documentKey(Uri.parse(romUriString)))
            }
        }
    }

    @Volatile private var stopped = false

    private data class PreparedGame(
        val bytes: ByteArray, val header: RomHeader, val crc: Long, val storage: GameStorage, val mirror: SaveMirror?,
    )

    private fun loadFailed(name: String) {
        Toast.makeText(this, getString(R.string.load_failed, name), Toast.LENGTH_SHORT).show()
        finish()
    }

    private fun prepareGame(uri: String, name: String): PreparedGame? {
        val rom = contentResolver.openInputStream(Uri.parse(uri))?.use { RomArchive.readRom(name, it) } ?: return null
        if (stopped) return null
        val header = RomHeader.parse(rom.fileName, rom.bytes.copyOf(minOf(rom.bytes.size, RomHeader.SIZE)))
        val crc = RomIndex.crc32Of(rom.bytes)
        val storage = GameStorage.forGame(filesDir, header.platform, header.title, header.gameCode, crc)
        SaveMirror.awaitIdle(storage)
        LegacyMigration.migrate(filesDir, name, crc, storage)
        storage.ensureDirs()
        val mirror = SaveMirror.forGame(this, storage, name)?.also {
            it.onUnavailable = { notifySync(getString(R.string.save_folder_unavailable)) }
            it.onPartialFailure = { count -> notifySync(getString(R.string.sync_partial, count)) }
            it.onRecovered = { notifySync(getString(R.string.sync_recovered)) }
            it.syncIn()
        }
        return PreparedGame(rom.bytes, header, crc, storage, mirror)
    }

    private fun notifySync(message: String) = runOnUiThread {
        if (!stopped && !isFinishing && !isDestroyed) Toast.makeText(this, message, Toast.LENGTH_LONG).show()
    }

    private fun startGame(game: PreparedGame, libraryKey: String) {
        val (romBytes, header, crc32, storage, mirror) = game
        saveMirror = mirror
        getSharedPreferences("player", MODE_PRIVATE).edit().remove("shader_id").apply()
        savedShader = ShaderSettings.forGame(this, storage.settings)
        val controls = ControlPrefs.load(this)
        input = InputMapper(controls)
        focusKeys = CompanionFocusKeys(controls)
        val audioOut = AudioOut()
        val gameView = findViewById<GameView>(R.id.game_view)
        gameView.setShader(savedShader)
        gameView.onShaderError = { message -> Toast.makeText(this, getString(R.string.shader_start_failed, message), Toast.LENGTH_LONG).show() }
        gameView.setColorCorrection(ColorSettings.forGame(this, storage.settings))
        gameView.setIntegerScaling(ScaleSettings.integer(this))
        gameView.setAspectRatio(AspectSettings.default(this))
        gameView.setTiltShift(TiltShiftSettings.default(this))
        val ambientOn = storage.settings.getString(GameSettingsKeys.AMBIENT) == GameSettingsKeys.AMBIENT_ON
        gameView.setAmbient(ambientOn)
        val cheatAccess = HardcoreMode.cheatAccess(this)
        emu = EmuThread(romBytes, storage.saveFile.absolutePath, gameView, audioOut, input, cheatAccess.generation)
        emu.hardcore = hardcore
        // No history to keep (and no cost) when no key can rewind.
        emu.rewindEnabled = controls.actions.containsKey(HotkeyAction.REWIND)
        stopHardcoreObserver = HardcoreMode.observe(this) { enabled -> if (enabled) emu.requestCheatLock() }
        if (cheatAccess.blocked || HardcoreMode.cheatAccess(this) != cheatAccess) emu.requestCheatLock()
        emu.onCheatsRejected = {
            runOnUiThread {
                if (!isFinishing) Toast.makeText(this, R.string.cheats_rejected, Toast.LENGTH_LONG).show()
            }
        }
        if (AutoState.save(this)) emu.autoSavePath = storage.autoState.absolutePath
        if (AutoState.load(this)) emu.autoLoadPath = storage.autoState.absolutePath
        emu.wideMode = when (storage.settings.getString(GameSettingsKeys.WIDE)) {
            GameSettingsKeys.WIDE_ON -> WideMode.WIDE
            GameSettingsKeys.WIDE_EXTRA -> WideMode.EXTRA
            else -> WideMode.OFF
        }
        emu.ambientOn = ambientOn
        saveMirror?.let { mirror ->
            emu.onSaveDataChanged = mirror::requestOut
            // After the core is unloaded, so the save it writes on the way out is included.
            emu.onStopped = { if (emu.loaded) mirror.finish() }
        }
        emu.away = !resumed
        emu.start()
        perfOverlay = PerfOverlayView(findViewById(android.R.id.content) as android.widget.FrameLayout, PerfOverlaySettings.default(this)) { emu.framesRun }
            .also { it.attach() }
        if (TouchControlsSettings.enabled(this)) addTouchController(gameView)

        // The quick menu and companion screen talk to the core, so wait until the emu thread has loaded it.
        waitForLoadThenSetUp(gameView, header, crc32, storage, libraryKey)
    }

    /** Settings > Controller > Touch controller: the on-screen GBA buttons, just above the game picture. */
    private fun addTouchController(gameView: GameView) {
        val root = gameView.parent as ViewGroup
        val view = TouchControllerView(this, TouchControlsSettings.positions(this),
            onKeys = { input.touchKeys = it }, onMenu = ::openQuickMenu)
        root.addView(view, root.indexOfChild(gameView) + 1, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        touchController = view
    }

    /** Wide view off, wide or extra wide for this game (from the companion screen's button), kept in the game's settings. */
    private fun setWide(mode: WideMode, storage: GameStorage) {
        if (mode != WideMode.OFF && !emu.wideAvailable) {
            Toast.makeText(this, R.string.wide_unavailable, Toast.LENGTH_SHORT).show()
            return
        }
        storage.settings.put(
            GameSettingsKeys.WIDE,
            when (mode) {
                WideMode.OFF -> null
                WideMode.WIDE -> GameSettingsKeys.WIDE_ON
                WideMode.EXTRA -> GameSettingsKeys.WIDE_EXTRA
            },
        )
        emu.wideMode = mode
        emu.requestSnapshot()
    }

    /** Ambient on or off for this game (from the companion screen's button), kept in the game's settings. */
    private fun setAmbient(on: Boolean, storage: GameStorage) {
        storage.settings.put(GameSettingsKeys.AMBIENT, if (on) GameSettingsKeys.AMBIENT_ON else null)
        emu.ambientOn = on
        findViewById<GameView>(R.id.game_view).setAmbient(on)
        emu.requestSnapshot()
    }

    private fun waitForLoadThenSetUp(gameView: GameView, header: RomHeader, crc32: Long, storage: GameStorage, libraryKey: String) {
        gameView.post(object : Runnable {
            override fun run() {
                if (stopped || isFinishing || isDestroyed) return
                if (!emu.isAlive) {
                    if (!emu.saveOpenFailed) return loadFailed(intent.getStringExtra(EXTRA_ROM_FILE_NAME).orEmpty())
                    Toast.makeText(this@PlayerActivity, R.string.game_save_unavailable, Toast.LENGTH_LONG).show()
                    finish()
                    return
                }
                if (emu.loaded) {
                    findViewById<View>(R.id.player_loading).visibility = View.GONE
                    val name = intent.getStringExtra(EXTRA_ROM_FILE_NAME).orEmpty()
                    GameMarksStore.recordPlayed(this@PlayerActivity, libraryKey)
                    GameMarksStore.setLastTitle(this@PlayerActivity, GameTitle.display(name, header.title))
                    if (resumed) resumedAtMs = SystemClock.elapsedRealtime()
                    quickMenu = QuickMenu(
                        context = this@PlayerActivity,
                        emu = emu,
                        states = SaveStates(storage),
                        initialShader = savedShader,
                        initialTilt = TiltShiftSettings.default(this@PlayerActivity),
                        initialIntegerScaling = ScaleSettings.integer(this@PlayerActivity),
                        hardcore = hardcore,
                        onSetFfSpeed = { emu.ffMultiplier = it },
                        onSetRewindSpeed = { emu.rewindMultiplier = it },
                        onSetShader = { savedShader = it; storage.settings.put(GameSettingsKeys.SHADER, it.id); gameView.setShader(it) },
                        onSetTiltShift = { TiltShiftSettings.setDefault(this@PlayerActivity, it); gameView.setTiltShift(it) },
                        onSetIntegerScaling = { ScaleSettings.setInteger(this@PlayerActivity, it); gameView.setIntegerScaling(it) },
                        onQuit = { finish() },
                        achievements = RetroAchievements::achievements,
                    )
                    saveMirror?.let { mirror ->
                        quickMenu!!.syncFailed = { mirror.failed }
                        quickMenu!!.retrySync = {
                            // Import only on a fresh launch, while game.sav is closed.
                            mirror.retryOut()
                            notifySync(getString(R.string.sync_retrying))
                        }
                    }
                    val notes = PlayerNotes(findViewById(android.R.id.content) as android.widget.FrameLayout).also { playerNotes = it }
                    hotkeys = HotkeyActions(
                        activity = this@PlayerActivity, emu = emu, states = SaveStates(storage), storage = storage, hardcore = hardcore,
                        quickMenu = quickMenu!!, notes = notes, onQuit = { finish() },
                    )
                    setUpCompanion(header, crc32, storage)
                } else {
                    gameView.postDelayed(this, 16)
                }
            }
        })
    }

    /**
     * Shows the companion on the screen the game isn't on: a Presentation on the
     * second screen when the game is on the main one, or [CompanionActivity] on the
     * main screen when the game was opened on the second one.
     */
    private fun setUpCompanion(header: RomHeader, crc32: Long, storage: GameStorage) {
        val manager = getSystemService(DisplayManager::class.java)
        val mode = CompanionSettings.mode(this)
        val controller = CompanionController(this, header.title, header.gameCode, crc32)
        // Keep one tree and one Lua session across display changes.
        var placed: CompanionPlacement.Target? = null
        var initialized = false
        refreshDisplay = refresh@{
            if (!started || stopped || isFinishing) return@refresh
            val game = display?.displayId ?: CompanionPlacement.MAIN_DISPLAY
            val available = manager.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)
                .filter { it.isValid && it.state != Display.STATE_OFF }.map { it.displayId }
            val target = CompanionPlacement.choose(game, available)
            if (placed == target && (target !is CompanionPlacement.Target.Presentation ||
                    companionPresentation?.isShowing == true || mode == CompanionMode.OFF)) return@refresh
            val active = mode.runsPack(target)
            val restore = controllingCompanion
            clearCompanionHost()
            placed = target
            emu.setCompanionActive(active)
            if (!active) {
                consentDialog?.dismiss()
                consentDialog = null
                if (mode == CompanionMode.BLANK_ART) showBlankCompanion(target, manager, header, crc32)
                return@refresh
            }
            when (target) {
                is CompanionPlacement.Target.Presentation -> manager.getDisplay(target.displayId)?.let { panel ->
                    val presentation = CompanionPresentation(this, panel, controller, onKey = ::handleKeyEvent)
                    try {
                        presentation.show()
                        companionPresentation = presentation
                    } catch (e: WindowManager.InvalidDisplayException) {
                        Log.w("PlayerActivity", "Companion display disconnected", e)
                    }
                }
                is CompanionPlacement.Target.Activity -> {
                    companionActivity = CompanionActivity.show(this, target.displayId, controller,
                        onKey = ::handleKeyEvent, onBecameTop = ::keepFocusOnGame)
                }
                CompanionPlacement.Target.Overlay -> Unit
            }
            if (companionPresentation == null && companionActivity == null) {
                placed = CompanionPlacement.Target.Overlay
                showOverlayTarget(controller)
            } else controller.onTextEntryEnded = ::returnFocusToGame
            companionScreen = controller
            quickMenu?.onShowCompanion = ::showCompanion
            if (!initialized) {
                initialized = true
                bindPack(controller, header, storage)
            }
            if (restore) showCompanion()
        }
        refreshDisplay?.invoke()
    }

    private var started = false
    private var refreshDisplay: (() -> Unit)? = null
    private val displays = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) { refreshDisplay?.invoke() }
        override fun onDisplayRemoved(displayId: Int) { refreshDisplay?.invoke() }
        override fun onDisplayChanged(displayId: Int) { refreshDisplay?.invoke() }
    }

    private fun clearCompanionHost() {
        companionScreen?.onTextEntryEnded = {}
        companionScreen?.onTextFocus = {}
        leaveCompanion()
        companionScreen = null
        companionOverlay?.let {
            it.destroy()
            (it.parent as? ViewGroup)?.removeView(it)
        }
        companionOverlay = null
        companionPresentation?.dismiss()
        companionPresentation = null
        companionActivity?.let(CompanionActivity::close)
        companionActivity = null
        quickMenu?.onShowCompanion = null
    }

    private fun bindPack(controller: CompanionController, header: RomHeader, storage: GameStorage) {
        val packsDir = File(filesDir, "packs")
        val manifest = storage.packId?.let { PackStore(packsDir).byId(it) } ?: return
        // Not handed to the emu thread at all, so neither of its scripts runs. The game's pack choice is kept.
        if (HardcoreMode.blocks(manifest, hardcore)) return controller.showBlocked(manifest.name)
        val packDir = File(packsDir, manifest.id)
        if (!controller.showPack(manifest, packDir)) return

        emu.activePackDir = packDir
        // What the pack's code is now: a write permission given to other code doesn't count.
        val fingerprint = if (manifest.canWriteMemory) PackFingerprint.of(packDir) else ""
        consent = SessionWriteConsent(
            read = { storage.writeConsent(manifest.id, fingerprint) },
            persist = { storage.setWriteConsent(manifest.id, it, fingerprint) },
        )
        emu.onSafetyFailure = { notifySync(getString(R.string.pack_backup_failed)) }
        fun applyPermission(permission: WritePermission) {
            val access = when (permission) {
                WritePermission.ALLOWED -> EmuThread.WriteAccess.ALLOWED
                WritePermission.ASK -> EmuThread.WriteAccess.ASK
                else -> EmuThread.WriteAccess.NONE
            }
            emu.writePermission = if (access == EmuThread.WriteAccess.ALLOWED) WritePermission.ASK else permission
            emu.answerWriteConsent(access, if (access == EmuThread.WriteAccess.ALLOWED) storage::safetyTarget else null)
        }
        applyPermission(writePermissionFor(manifest))
        refreshWritePermission = {
            consent.retryDenial()
            val now = writePermissionFor(manifest)
            if (now != emu.writePermission && consentDialog?.isShowing != true &&
                !(emu.preparingWrite && now == WritePermission.ALLOWED)) applyPermission(now)
        }
        // Named as the library shows it ("The Legend of Zelda: The Minish Cap"), not by its header code.
        val gameName = GameTitle.display(intent.getStringExtra(EXTRA_ROM_FILE_NAME).orEmpty(), header.title)
        emu.onWriteConsentNeeded = { runOnUiThread { askWriteConsent(manifest, gameName, storage) } }
        // Each snapshot is the whole screen's state, so only the newest matters: while one is waiting for the UI
        // thread, a newer one replaces it instead of queueing behind it (a slow device fell further and further behind).
        val pendingSnapshot = AtomicReference<Map<String, Any?>?>(null)
        emu.onSnapshot = { snapshot ->
            if (pendingSnapshot.getAndSet(snapshot) == null) {
                runOnUiThread { pendingSnapshot.getAndSet(null)?.let { companionScreen?.update(it) } }
            }
        }
        // Taps on the companion screen reach the pack's Lua through the emu thread.
        emu.onActionResult = { result -> runOnUiThread { companionScreen?.applyScriptResult(result) } }
        controller.onUiChange = emu::setUiState
        controller.onScriptCall = { name, args ->
            when {
                WideControl.handles(name) -> setWide(WideControl.next(emu.wideMode, args), storage)
                AmbientControl.handles(name) -> setAmbient(AmbientControl.next(emu.ambientOn, args), storage)
                WritePermissionControl.handles(name) -> reaskWriteConsent(manifest, gameName, storage)
                else -> emu.callAction(name, args)
            }
        }
        emu.setUiState(controller.uiState)
        emu.configurePack(manifest)
    }

    /** What the pack's permission button shows: the stored answer, unless Settings or hardcore keep packs from changing games. */
    private fun writePermissionFor(manifest: PackManifest): WritePermission = when {
        !manifest.canWriteMemory -> WritePermission.NONE
        hardcore || !CompanionSettings.allowWrites(this) -> WritePermission.OFF
        else -> when (consent.current()) {
            true -> WritePermission.ALLOWED
            false -> WritePermission.DENIED
            null -> WritePermission.ASK
        }
    }

    /**
     * The permission button: the player is asked again now, whatever they answered before. A new grant keeps the original
     * recovery point and creates a separate snapshot for the current session. Nothing to ask when the pack can't change games here at all.
     */
    private fun reaskWriteConsent(manifest: PackManifest, gameTitle: String, storage: GameStorage) {
        runOnUiThread {
            when (writePermissionFor(manifest)) {
                WritePermission.NONE -> Unit
                WritePermission.OFF -> Toast.makeText(
                    this, if (hardcore) R.string.pack_permission_hardcore else R.string.pack_permission_off, Toast.LENGTH_LONG,
                ).show()
                else -> askWriteConsent(manifest, gameTitle, storage)
            }
        }
    }

    /** The first time a pack is about to change a game: asks, pausing the game meanwhile. Saved per pack and game, for this version of the pack. */
    private fun askWriteConsent(manifest: PackManifest, gameTitle: String, storage: GameStorage) {
        if (stopped || isFinishing || isDestroyed || emu.activePack !== manifest || consentDialog?.isShowing == true) return
        emu.awaitingConsent = true
        fun answer(allowed: Boolean) {
            if (allowed && !hardcore && CompanionSettings.allowWrites(this)) {
                emu.writePermission = WritePermission.ASK
                emu.answerWriteConsent(EmuThread.WriteAccess.ALLOWED, storage::safetyTarget, consent.prepareGrant())
            } else {
                emu.answerWriteConsent(EmuThread.WriteAccess.NONE)
                emu.writePermission = WritePermission.DENIED
                if (!consent.deny()) notifySync(getString(R.string.pack_consent_failed))
            }
            emu.awaitingConsent = false
        }
        consentDialog = AlertDialog.Builder(this)
            .setTitle(R.string.pack_write_title)
            .setMessage(getString(R.string.pack_write_message, manifest.name, gameTitle))
            .setPositiveButton(R.string.pack_write_allow) { _, _ -> answer(true) }
            .setNegativeButton(R.string.pack_write_deny) { _, _ -> answer(false) }
            .setOnDismissListener { if (consentDialog === it) consentDialog = null }
            .setCancelable(false)
            .show()
    }

    /** [CompanionMode.BLANK_ART]: a black second screen with the faded cartridge, no pack and no touch. */
    private fun showBlankCompanion(target: CompanionPlacement.Target, displayManager: DisplayManager, header: RomHeader, crc32: Long) {
        val blank: (Context) -> View = { ctx -> CompanionBlankView(ctx, GameTitle.display(intent.getStringExtra(EXTRA_ROM_FILE_NAME).orEmpty(), header.title), header.gameCode, header.platform, crc32) }
        when (target) {
            is CompanionPlacement.Target.Presentation -> {
                val display = displayManager.getDisplay(target.displayId) ?: return
                val presentation = CompanionPresentation(this, display, null, onKey = ::handleKeyEvent, blank = blank)
                try {
                    presentation.show()
                    companionPresentation = presentation
                } catch (e: WindowManager.InvalidDisplayException) {
                    Log.w("PlayerActivity", "Second screen unavailable, leaving it blank", e)
                }
            }
            is CompanionPlacement.Target.Activity ->
                companionActivity = CompanionActivity.show(this, target.displayId, null, onKey = ::handleKeyEvent, onBecameTop = ::keepFocusOnGame, blank = blank)
            CompanionPlacement.Target.Overlay -> Unit
        }
    }

    /**
     * Keeps the controller on the game. Android sends controller input to the focused
     * window, and focus can follow the "top" activity to the other screen: that happens
     * when [CompanionActivity] opens on the main screen, or is raised there again. The
     * companion's windows can't take focus themselves (and a [CompanionPresentation] is no
     * activity at all), so this is the one case to handle: each time, if the game is no
     * longer the top resumed activity a moment later, it moves itself back to the front
     * and takes the controller back.
     * Not while the quick menu is open (it has focus then) or the game is in the background.
     */
    private fun keepFocusOnGame() {
        val decor = window.decorView
        decor.removeCallbacks(reclaimFocus)
        decor.postDelayed(reclaimFocus, FOCUS_CHECK_DELAY_MS)
    }

    /**
     * After typing in the companion: restart this same instance on its own display (as [reclaimFocus] does) so that
     * display is the top focused one again and the controller reaches the game, whether or not Android thinks the
     * game's activity is still on top. Waits a moment for the keyboard to go away first.
     */
    private fun returnFocusToGame() {
        val decor = window.decorView
        decor.postDelayed({
            if (resumed && !isFinishing && quickMenu?.isShowing != true) {
                val intent = Intent(this, PlayerActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT)
                val options = ActivityOptions.makeBasic().setLaunchDisplayId(display?.displayId ?: CompanionPlacement.MAIN_DISPLAY)
                startActivity(intent, options.toBundle())
            }
        }, TEXT_ENTRY_FOCUS_DELAY_MS)
    }

    private val reclaimFocus = Runnable {
        if (resumed && !isFinishing && !topResumed && quickMenu?.isShowing != true) {
            // Restart this same instance on its own display: unlike moveTaskToFront (a no-op
            // when the task is already in front on its display), an activity start makes that
            // display the top focused one, and key events follow it there.
            val intent = Intent(this, PlayerActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT)
            val options = ActivityOptions.makeBasic().setLaunchDisplayId(display?.displayId ?: CompanionPlacement.MAIN_DISPLAY)
            startActivity(intent, options.toBundle())
        }
    }

    /** Shared by this activity and the companion screen, so the game gets the controller whichever window has focus. */
    private fun handleKeyEvent(event: KeyEvent): Boolean {
        val down = when (event.action) {
            KeyEvent.ACTION_DOWN -> true
            KeyEvent.ACTION_UP -> false
            else -> return false
        }
        if (event.keyCode == KeyEvent.KEYCODE_BACK && quickMenu == null) {
            if (down) finish()
            return true
        }
        if (controllingCompanion) return overlayKey(event, down)
        if (event.keyCode == KeyEvent.KEYCODE_BACK) {
            if (down && event.repeatCount == 0) openQuickMenu()
            return true
        }
        if (!::input.isInitialized) return false
        return when (val result = input.onKey(event.keyCode, down, event.repeatCount)) {
            KeyResult.Ignored -> false
            KeyResult.Consumed -> true
            is KeyResult.Action -> {
                perform(result.action)
                true
            }
        }
    }

    /** Puts the companion over the game, hidden until the hotkey or the quick menu calls it up. */
    private fun showOverlayTarget(controller: CompanionController) {
        val gameView = findViewById<GameView>(R.id.game_view)
        val root = gameView.parent as ViewGroup
        val overlay = CompanionOverlay(this, controller, onDismiss = ::hideCompanion)
        root.addView(overlay, root.indexOfChild(gameView) + 1, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        companionOverlay = overlay
    }

    private var controllingCompanion = false

    private fun toggleCompanion() {
        if (controllingCompanion) hideCompanion() else showCompanion()
    }

    private fun showCompanion() {
        if (controllingCompanion) return
        if (companionScreen == null) {
            emu.paused = false
            return
        }
        controllingCompanion = true
        focusKeys.reset()
        input.releaseAll()
        touchController?.releaseAll()
        touchController?.visibility = View.GONE
        emu.paused = true
        companionOverlay?.show()
        val displaced = focusKeys.displaced
        companionScreen?.pad?.enter(displaced)
        playerNotes?.show(if (displaced == null) getString(R.string.focus_companion)
            else getString(R.string.focus_companion_remap, KeyNames.name(displaced)))
        emu.requestSnapshot()
    }

    private fun hideCompanion() {
        if (!controllingCompanion) return
        leaveCompanion()
        playerNotes?.show(getString(R.string.focus_game))
    }

    private fun leaveCompanion() {
        if (!controllingCompanion) return
        controllingCompanion = false
        focusKeys.reset()
        companionScreen?.pad?.leave()
        companionOverlay?.hide()
        touchController?.visibility = View.VISIBLE
        input.releaseAll()
        emu.paused = false
    }

    /** Lifts held keys first, so nothing stays pressed while the menu has the focus. */
    private fun openQuickMenu() {
        if (::input.isInitialized) input.releaseAll()
        touchController?.releaseAll()
        quickMenu?.show()
    }

    // Handle pad keys before Compose can route them to an unrelated focused field.
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (controllingCompanion && focusKeys.intercept(event.keyCode) && handleKeyEvent(event)) return true
        return super.dispatchKeyEvent(event)
    }

    private fun overlayKey(event: KeyEvent, down: Boolean): Boolean {
        val key = focusKeys.route(event.keyCode, down, event.repeatCount, ::hideCompanion) ?: return true
        if (companionScreen?.pad?.key(key) != true &&
            (key == KeyEvent.KEYCODE_BACK || key == KeyEvent.KEYCODE_BUTTON_B || key == KeyEvent.KEYCODE_ESCAPE)) hideCompanion()
        return true
    }

    private fun perform(action: HotkeyAction) {
        if (action == HotkeyAction.QUICK_MENU) return openQuickMenu()
        if (action == HotkeyAction.COMPANION) return toggleCompanion()
        // A dialog (exit) takes the focus: lift what's held first.
        if (action == HotkeyAction.EXIT) input.releaseAll()
        hotkeys?.perform(action)
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean =
        handleKeyEvent(event) || super.onKeyDown(keyCode, event)

    override fun onKeyUp(keyCode: Int, event: KeyEvent): Boolean =
        handleKeyEvent(event) || super.onKeyUp(keyCode, event)

    override fun onTopResumedActivityChanged(isTopResumedActivity: Boolean) {
        super.onTopResumedActivityChanged(isTopResumedActivity)
        topResumed = isTopResumedActivity
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        // A key released after focus moved elsewhere would never reach us and stay held.
        if (!hasFocus && ::input.isInitialized) {
            input.releaseAll()
            focusKeys.reset()
        }
    }

    /** True while the second screen's companion is put away because the game left the foreground (Home). */
    private var companionAway = false

    /** Home or the menu button: the game goes to the background, so the companion goes with it instead of staying on the other screen. */
    override fun onStop() {
        started = false
        getSystemService(DisplayManager::class.java).unregisterDisplayListener(displays)
        companionPresentation?.let { it.hide(); companionAway = true }
        companionActivity?.activity?.let { it.moveTaskToBack(true); companionAway = true }
        super.onStop()
    }

    /** Back in the foreground: bring the companion back. */
    override fun onStart() {
        super.onStart()
        started = true
        getSystemService(DisplayManager::class.java).registerDisplayListener(displays, null)
        if (companionAway) {
            companionAway = false
            companionPresentation?.let {
                if (it.display.isValid && it.display.state != Display.STATE_OFF) {
                    try { it.show() } catch (_: WindowManager.InvalidDisplayException) {
                        it.dismiss()
                        companionPresentation = null
                    }
                }
            }
            companionActivity?.let { CompanionActivity.raise(this, it) }
        }
        refreshDisplay?.invoke()
    }

    /** When this screen last came to the front, for the playtime total; 0 while it is not in front. */
    private var resumedAtMs = 0L

    override fun onPause() {
        resumed = false
        if (resumedAtMs != 0L) {
            GameMarksStore.addPlaytime(this, SystemClock.elapsedRealtime() - resumedAtMs)
            resumedAtMs = 0L
        }
        super.onPause()
        if (::emu.isInitialized) {
            emu.away = true
            emu.requestAutoSave() // the app may be killed while in the background, so don't wait for onDestroy
        }
        if (!stopped && ::emu.isInitialized && emu.loaded) saveMirror?.requestOut()
    }

    override fun onResume() {
        super.onResume()
        resumed = true
        if (::emu.isInitialized) {
            if (emu.loaded) resumedAtMs = SystemClock.elapsedRealtime()
            // Foreground state is independent from a menu, overlay or consent dialog.
            emu.away = false
        }
        refreshWritePermission?.invoke()
    }

    override fun onDestroy() {
        stopHardcoreObserver?.invoke()
        achievementPopups?.detach()
        playerNotes?.remove()
        perfOverlay?.detach()
        stopSession()
        if (current?.get() === this) current = null
        window.decorView.removeCallbacks(reclaimFocus)
        refreshDisplay = null
        clearCompanionHost()
        super.onDestroy()
    }

    private fun stopSession() {
        if (stopped) return
        stopped = true
        if (::emu.isInitialized) {
            val closing = emu
            closing.shutdown()
            sessionQueue.execute { closing.join() }
        }
    }

    companion object {
        private var current: WeakReference<PlayerActivity>? = null
        private val sessionQueue = Executors.newSingleThreadExecutor { task ->
            Thread(task, "gbaduo-session").apply { isDaemon = true }
        }
        const val EXTRA_ROM_URI = "rom_uri"
        const val EXTRA_ROM_FILE_NAME = "rom_file_name"
        private const val FOCUS_CHECK_DELAY_MS = 400L
        private const val TEXT_ENTRY_FOCUS_DELAY_MS = 250L
    }
}
