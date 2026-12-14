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
import com.khumam.gbaduo.emu.InputMapper
import com.khumam.gbaduo.emu.PerfOverlaySettings
import com.khumam.gbaduo.emu.ScaleSettings
import com.khumam.gbaduo.emu.ShaderChoice
import com.khumam.gbaduo.emu.ShaderSettings
import com.khumam.gbaduo.emu.TiltShiftSettings
import com.khumam.gbaduo.library.GameTitle
import com.khumam.gbaduo.library.GameMarksStore
import com.khumam.gbaduo.library.RomArchive
import com.khumam.gbaduo.library.RomHeader
import com.khumam.gbaduo.library.RomIndex
import com.khumam.gbaduo.controls.ControlPrefs
import com.khumam.gbaduo.controls.TouchControlsSettings
import com.khumam.gbaduo.controls.HotkeyAction
import com.khumam.gbaduo.emu.KeyResult
import com.khumam.gbaduo.storage.GameSettingsKeys
import com.khumam.gbaduo.storage.GameStorage
import com.khumam.gbaduo.storage.LegacyMigration
import com.khumam.gbaduo.storage.SaveMirror
import java.io.File

class PlayerActivity : Activity() {

    private lateinit var input: InputMapper

    /** Read once as the game starts; see [HardcoreMode]. */
    private val hardcore by lazy { HardcoreMode.enabled(this) }
    private lateinit var emu: EmuThread
    private var stopHardcoreObserver: (() -> Unit)? = null
    private lateinit var audioOut: AudioOut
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

    /** The write-permission question while it is up: one at a time, however often the pack's button is pressed. */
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

        // A zip is unpacked here: the core gets the ROM's own bytes either way.
        val rom = runCatching {
            contentResolver.openInputStream(Uri.parse(romUriString))?.use { RomArchive.readRom(romFileName, it) }
        }.getOrNull()
        if (rom == null) {
            Toast.makeText(this, getString(R.string.load_failed, romFileName), Toast.LENGTH_SHORT).show()
            finish()
            return
        }
        val romBytes = rom.bytes
        GameMarksStore.recordPlayed(this, romFileName)   // feeds the home screen's Recent filter

        // Everything about this game lives in one folder keyed by platform + ROM CRC.
        // mGBA's own CRC32 is over the same bytes, so this matches NativeCore.crc32().
        val header = RomHeader.parse(rom.fileName, romBytes.copyOf(minOf(romBytes.size, RomHeader.SIZE)))
        val crc32 = RomIndex.crc32Of(romBytes)
        GameMarksStore.setLastTitle(this, GameTitle.display(romFileName, header.title))   // the second screen's clock
        val storage = GameStorage.forGame(filesDir, header.platform, header.title, header.gameCode, crc32)
        LegacyMigration.migrate(filesDir, romFileName, crc32, storage)
        storage.ensureDirs()
        // Shaders used to be one app-wide choice; they are per game now (Library > Game settings).
        getSharedPreferences("player", MODE_PRIVATE).edit().remove("shader_id").apply()
        savedShader = ShaderSettings.forGame(this, storage.settings)

        // With a save folder set, take in newer saves from it (another device) before the
        // core opens game.sav, then mirror changes out while playing.
        saveMirror = SaveMirror.forGame(this, storage, romFileName)?.also { mirror ->
            mirror.onUnavailable = {
                runOnUiThread { Toast.makeText(this, R.string.save_folder_unavailable, Toast.LENGTH_LONG).show() }
            }
            mirror.syncIn()
        }

        val controls = ControlPrefs.load(this)
        input = InputMapper(controls)
        audioOut = AudioOut()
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
            emu.onStopped = { mirror.finish() }
        }
        emu.start()
        perfOverlay = PerfOverlayView(findViewById(android.R.id.content) as android.widget.FrameLayout, PerfOverlaySettings.default(this)) { emu.framesRun }
            .also { it.attach() }
        if (TouchControlsSettings.enabled(this)) addTouchController(gameView)

        // The quick menu and companion screen talk to the core, so wait until the emu thread has loaded it.
        waitForLoadThenSetUp(gameView, header, crc32, storage)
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

    private fun waitForLoadThenSetUp(gameView: GameView, header: RomHeader, crc32: Long, storage: GameStorage) {
        gameView.post(object : Runnable {
            override fun run() {
                if (!emu.isAlive) return
                if (emu.loaded) {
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
        val displayManager = getSystemService(DisplayManager::class.java)
        val gameDisplay = display?.displayId ?: CompanionPlacement.MAIN_DISPLAY
        val presentationDisplays = displayManager.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION).map { it.displayId }
        val placement = CompanionPlacement.choose(gameDisplay, presentationDisplays)
        // With a second screen, the player may want it left alone or just dark; one screen keeps the on-demand overlay.
        if (placement !is CompanionPlacement.Target.Overlay) {
            when (CompanionSettings.mode(this)) {
                CompanionMode.OFF -> return
                CompanionMode.BLANK_ART -> {
                    showBlankCompanion(placement, displayManager, header, crc32)
                    return
                }
                CompanionMode.ACTIVE -> Unit
            }
        }
        val controller = CompanionController(this, header.title, header.gameCode, crc32)
        when (val target = placement) {
            is CompanionPlacement.Target.Presentation -> {
                val display = displayManager.getDisplay(target.displayId) ?: return
                val presentation = CompanionPresentation(this, display, controller, onKey = ::handleKeyEvent)
                try {
                    presentation.show()
                } catch (e: WindowManager.InvalidDisplayException) {
                    // The second screen was listed but went away (or off) before the window opened: over the game instead.
                    Log.w("PlayerActivity", "Companion screen unavailable, showing it over the game", e)
                    showOverlayTarget(controller)
                }
                if (companionOverlay == null) companionPresentation = presentation
            }
            is CompanionPlacement.Target.Activity -> {
                companionActivity = CompanionActivity.show(this, target.displayId, controller, onKey = ::handleKeyEvent, onBecameTop = ::keepFocusOnGame)
                    ?: return
            }
            CompanionPlacement.Target.Overlay -> showOverlayTarget(controller)
        }
        companionScreen = controller
        // Typing in a pack's text field makes the companion's window focusable; when it ends the game takes the controller back.
        if (companionOverlay == null) controller.onTextEntryEnded = ::returnFocusToGame

        val packsDir = File(filesDir, "packs")
        val manifest = storage.packId?.let { PackStore(packsDir).byId(it) } ?: return
        // Not handed to the emu thread at all, so neither of its scripts runs. The game's pack choice is kept.
        if (HardcoreMode.blocks(manifest, hardcore)) return controller.showBlocked(manifest.name)
        val packDir = File(packsDir, manifest.id)
        if (!controller.showPack(manifest, packDir)) return

        emu.activePackDir = packDir
        // What the pack's code is now: a write permission given to other code doesn't count.
        val fingerprint = if (manifest.canWriteMemory) PackFingerprint.of(packDir) else ""
        emu.writeAccess = writeAccessFor(manifest, storage, fingerprint)
        emu.writePermission = writePermissionFor(manifest, storage, fingerprint)
        refreshWritePermission = {
            val now = writePermissionFor(manifest, storage, fingerprint)
            // Not while the question is up: its answer sets both.
            if (now != emu.writePermission && consentDialog?.isShowing != true) {
                emu.writeAccess = writeAccessFor(manifest, storage, fingerprint)   // what the button shows is what holds
                emu.writePermission = now
                emu.requestSnapshot()
            }
        }
        // Named as the library shows it ("The Legend of Zelda: The Minish Cap"), not by its header code.
        val gameName = GameTitle.display(intent.getStringExtra(EXTRA_ROM_FILE_NAME).orEmpty(), header.title)
        emu.onWriteConsentNeeded = { runOnUiThread { askWriteConsent(manifest, gameName, storage, fingerprint) } }
        emu.activePack = manifest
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
                WritePermissionControl.handles(name) -> reaskWriteConsent(manifest, gameName, storage, fingerprint)
                else -> emu.callAction(name, args)
            }
        }
        emu.setUiState(controller.uiState)
    }

    /**
     * May [manifest]'s actions change this game? Only when the pack asks for it, the
     * "Allow packs to write to the game" setting is on, and the player allowed this pack
     * for this game; [EmuThread.WriteAccess.ASK] when they haven't been asked yet.
     */
    private fun writeAccessFor(manifest: PackManifest, storage: GameStorage, fingerprint: String): EmuThread.WriteAccess = when {
        hardcore || !manifest.canWriteMemory || !CompanionSettings.allowWrites(this) -> EmuThread.WriteAccess.NONE
        else -> when (storage.writeConsent(manifest.id, fingerprint)) {
            true -> EmuThread.WriteAccess.ALLOWED
            false -> EmuThread.WriteAccess.NONE
            null -> EmuThread.WriteAccess.ASK
        }
    }

    /** What the pack's permission button shows: the stored answer, unless Settings or hardcore keep packs from changing games. */
    private fun writePermissionFor(manifest: PackManifest, storage: GameStorage, fingerprint: String): WritePermission = when {
        !manifest.canWriteMemory -> WritePermission.NONE
        hardcore || !CompanionSettings.allowWrites(this) -> WritePermission.OFF
        else -> when (storage.writeConsent(manifest.id, fingerprint)) {
            true -> WritePermission.ALLOWED
            false -> WritePermission.DENIED
            null -> WritePermission.ASK
        }
    }

    /**
     * The permission button: the player is asked again now, whatever they answered before. A Yes gets a safety save
     * state only when there is none yet: the one there was made before the pack's first change, and a new one would
     * already hold the pack's changes. Nothing to ask when the pack can't change games here at all.
     */
    private fun reaskWriteConsent(manifest: PackManifest, gameTitle: String, storage: GameStorage, fingerprint: String) {
        runOnUiThread {
            when (writePermissionFor(manifest, storage, fingerprint)) {
                WritePermission.NONE -> Unit
                WritePermission.OFF -> Toast.makeText(
                    this, if (hardcore) R.string.pack_permission_hardcore else R.string.pack_permission_off, Toast.LENGTH_LONG,
                ).show()
                else -> askWriteConsent(manifest, gameTitle, storage, fingerprint, reask = true)
            }
        }
    }

    /** The first time a pack is about to change a game: asks, pausing the game meanwhile. Saved per pack and game, for this version of the pack. */
    private fun askWriteConsent(manifest: PackManifest, gameTitle: String, storage: GameStorage, fingerprint: String, reask: Boolean = false) {
        if (isFinishing || isDestroyed || consentDialog?.isShowing == true) return
        val wasPaused = emu.paused
        emu.paused = true
        fun answer(allowed: Boolean) {
            storage.setWriteConsent(manifest.id, allowed, fingerprint)
            emu.writePermission = if (allowed) WritePermission.ALLOWED else WritePermission.DENIED
            emu.requestSnapshot()
            emu.answerWriteConsent(
                if (allowed) EmuThread.WriteAccess.ALLOWED else EmuThread.WriteAccess.NONE,
                // A save state to go back to, made just before the pack's first change (kept when re-asked).
                safetyState = storage.beforePackWriteState.takeIf { allowed && !(reask && it.exists()) }?.absolutePath,
            )
            emu.paused = wasPaused || !resumed
        }
        consentDialog = AlertDialog.Builder(this)
            .setTitle(R.string.pack_write_title)
            .setMessage(getString(R.string.pack_write_message, manifest.name, gameTitle))
            .setPositiveButton(R.string.pack_write_allow) { _, _ -> answer(true) }
            .setNegativeButton(R.string.pack_write_deny) { _, _ -> answer(false) }
            .setOnDismissListener { consentDialog = null }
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
        if (companionOverlay?.isShowing == true) return overlayKey(event, down)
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
        quickMenu?.onShowCompanion = ::showCompanion
    }

    /** The overlay's hotkey: up when hidden, away when up. Nothing to do when the companion has a screen of its own. */
    private fun toggleCompanion() {
        if (companionOverlay?.isShowing == true) hideCompanion() else showCompanion()
    }

    /** Pauses the game while the companion is up: it is read and tapped, the game can't be seen. */
    private fun showCompanion() {
        val overlay = companionOverlay ?: return
        if (overlay.isShowing) return
        if (::input.isInitialized) input.releaseAll()
        // The companion sits under the touch controller in the view stack, so the controller steps aside.
        touchController?.visibility = View.GONE
        emu.paused = true
        overlay.show()
        emu.requestSnapshot()
    }

    private fun hideCompanion() {
        val overlay = companionOverlay ?: return
        if (!overlay.isShowing) return
        overlay.hide()
        touchController?.visibility = View.VISIBLE
        if (::input.isInitialized) input.releaseAll()
        emu.paused = !resumed
    }

    /** Lifts held keys first, so nothing stays pressed while the menu has the focus. */
    private fun openQuickMenu() {
        if (::input.isInitialized) input.releaseAll()
        touchController?.releaseAll()
        quickMenu?.show()
    }

    /**
     * Buttons while the companion is over the game (touch only): Back and the companion hotkey put it away, nothing
     * else does anything. The input mapper still sees every key, so a hotkey combo is recognised and nothing is left held.
     */
    private fun overlayKey(event: KeyEvent, down: Boolean): Boolean {
        if (event.keyCode == KeyEvent.KEYCODE_BACK) {
            if (down && event.repeatCount == 0) hideCompanion()
            return true
        }
        if (!::input.isInitialized) return true
        val result = input.onKey(event.keyCode, down, event.repeatCount)
        if (result is KeyResult.Action && result.action == HotkeyAction.COMPANION) hideCompanion()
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
        if (!hasFocus && ::input.isInitialized) input.releaseAll()
    }

    /** True while the second screen's companion is put away because the game left the foreground (Home). */
    private var companionAway = false

    /** Home or the menu button: the game goes to the background, so the companion goes with it instead of staying on the other screen. */
    override fun onStop() {
        companionPresentation?.let { it.hide(); companionAway = true }
        companionActivity?.activity?.let { it.moveTaskToBack(true); companionAway = true }
        super.onStop()
    }

    /** Back in the foreground: bring the companion back. */
    override fun onStart() {
        super.onStart()
        if (!companionAway) return
        companionAway = false
        try {
            companionPresentation?.show()
        } catch (e: WindowManager.InvalidDisplayException) {
            Log.w("PlayerActivity", "Companion screen unavailable after returning", e)
        }
        companionActivity?.let { CompanionActivity.raise(this, it) }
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
            emu.paused = true
            emu.away = true
            emu.requestAutoSave() // the app may be killed while in the background, so don't wait for onDestroy
        }
        saveMirror?.requestOut()
    }

    override fun onResume() {
        super.onResume()
        resumed = true
        resumedAtMs = SystemClock.elapsedRealtime()
        if (::emu.isInitialized) {
            emu.paused = companionOverlay?.isShowing == true
            emu.away = false
        }
        refreshWritePermission?.invoke()
    }

    override fun onDestroy() {
        stopHardcoreObserver?.invoke()
        achievementPopups?.detach()
        playerNotes?.remove()
        perfOverlay?.detach()
        if (::emu.isInitialized) {
            emu.shutdown()
            emu.join(1000)
        }
        if (::audioOut.isInitialized) audioOut.release()
        window.decorView.removeCallbacks(reclaimFocus)
        companionPresentation?.dismiss()
        companionOverlay?.destroy()
        companionActivity?.let(CompanionActivity::close)
        super.onDestroy()
    }

    companion object {
        const val EXTRA_ROM_URI = "rom_uri"
        const val EXTRA_ROM_FILE_NAME = "rom_file_name"
        private const val FOCUS_CHECK_DELAY_MS = 400L
        private const val TEXT_ENTRY_FOCUS_DELAY_MS = 250L
    }
}
