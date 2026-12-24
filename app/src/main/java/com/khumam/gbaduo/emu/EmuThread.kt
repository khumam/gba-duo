package com.khumam.gbaduo.emu

import android.os.Process
import android.util.Log
import com.khumam.gbaduo.achievements.AchievementList
import com.khumam.gbaduo.achievements.RetroAchievements
import com.khumam.gbaduo.cheats.GameCheats
import com.khumam.gbaduo.companion.CompanionSnapshot
import com.khumam.gbaduo.companion.LuaScript
import com.khumam.gbaduo.companion.NativeCoreMemoryReader
import com.khumam.gbaduo.companion.PackManifest
import com.khumam.gbaduo.companion.PackVariant
import com.khumam.gbaduo.companion.RomVersion
import com.khumam.gbaduo.companion.WideMode
import com.khumam.gbaduo.companion.WideState
import com.khumam.gbaduo.storage.StateFiles
import com.khumam.gbaduo.companion.WritePermission
import java.io.File
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicReference

/**
 * Owns the native core for one play session. Runs frames paced to the GBA's
 * native rate (or faster under fast-forward) on its own thread.
 */
class EmuThread(
    romBytes: ByteArray,
    private val savePath: String,
    private val gameView: GameView,
    private val audioOut: AudioOut,
    private val input: InputMapper,
    private val cheatGeneration: Long,
) : Thread("gbaduo-emu") {

    @Volatile private var running = true
    @Volatile var paused = false
    @Volatile var awaitingConsent = false

    /** The game left the foreground: it stops at once, without asking [PauseGate]. */
    @Volatile var away = false
    @Volatile var ffMultiplier = 2

    /** While rewinding, how many frames back each shown frame steps (1 is real time). */
    @Volatile var rewindMultiplier = 1

    /** Hardcore mode: no fast-forward, no rewind, no save or load states, no writes to the game. Set before [start]. */
    @Volatile var hardcore = false

    /** Keep a rewind history ([REWIND_FRAMES]) so holding the rewind key goes back in time. Set before [start]. */
    @Volatile var rewindEnabled = false
    private var rewindOn = false
    @Volatile private var cheatLockRequested = false
    private var cheatLockApplied = false

    /** Can be requested from Settings while the current game is running. */
    fun requestCheatLock() {
        cheatLockRequested = true
    }

    /** Called on the emulation thread if mGBA rejects any enabled cheat set. */
    var onCheatsRejected: (() -> Unit)? = null

    private val frameNanos = (1_000_000_000.0 / 59.7275).toLong()

    /** Only until the core has its own copy: a whole ROM (up to 32 MB) shouldn't be held twice. */
    @Volatile private var romBytes: ByteArray? = romBytes

    private val stateRequests = StateRequests()
    @Volatile var saveOpenFailed = false
        private set
    @Volatile var lastStateResult: Boolean? = null

    @Volatile var loaded = false
        private set

    /** Set by PlayerActivity once a pack is assigned; null means no companion data to compute. */
    @Volatile private var configuredPack: PackManifest? = null
    @Volatile private var companionEnabled = true
    val activePack: PackManifest? get() = if (companionEnabled) configuredPack else null

    fun configurePack(pack: PackManifest) {
        configuredPack = pack
        requestSnapshot()
    }

    /** Changes are consumed on the emulator thread, including while the game is paused. */
    fun setCompanionActive(active: Boolean) {
        companionEnabled = active
        if (!active) {
            pendingCalls.clear()
            consentAsked = false
            awaitingConsent = false
        }
        requestSnapshot()
    }

    /** Must be set alongside [activePack] — where its `manifest.scriptFile` (if any) lives. */
    @Volatile var activePackDir: File? = null

    /** Called on the snapshot worker thread (not the main thread, not the emu thread) with each new snapshot, in order. */
    @Volatile var onSnapshot: ((Map<String, Any?>) -> Unit)? = null

    /** Called on the emu thread with what a script action returned (UI actions for the companion screen). */
    @Volatile var onActionResult: ((Any?) -> Unit)? = null

    /** Whether the active pack's actions may change the game's memory (`mem.write*`). */
    enum class WriteAccess {
        /** No: the pack doesn't ask, the setting is off, or the player said no. Writes are refused. */
        NONE,

        /** Yes: the player allowed this pack for this game. */
        ALLOWED,

        /** Not decided yet: the next action waits while [onWriteConsentNeeded] asks the player. */
        ASK,
    }

    /** The Wide view mode the player chose for this game (it also needs the pack's game.lua to define `wide()`). */
    @Volatile var wideMode = WideMode.OFF

    /** Ambient for this game, here so the companion screen's button shows its state. */
    @Volatile var ambientOn = false

    /** What the pack's permission button shows (see WritePermissionControl); set by PlayerActivity. */
    @Volatile var writePermission = com.khumam.gbaduo.companion.WritePermission.NONE
    private var lightingRequested = false
    private val lookValues = FloatArray(AmbientLook.FIELDS)
    private var look: AmbientLook? = null
    private var lookCheckedAt = Long.MIN_VALUE / 2

    /** The active pack's game.lua defines `ambient()`: it has a look for Ambient. Set on the emu thread. */
    @Volatile var ambientAvailable = false
        private set
    private val world = IntArray(2)

    /** The active pack's game.lua defines `wide()`: Wide view can be turned on. Set on the emu thread. */
    @Volatile var wideAvailable = false
        private set

    /** Set by PlayerActivity with the pack; see [answerWriteConsent]. */
    private val writeGuard = PackWriteGuard()
    private val writeAccess get() = writeGuard.access
    val preparingWrite get() = writeGuard.pending
    @Volatile var onSafetyFailure: (() -> Unit)? = null

    /**
     * Called on this thread, once, when an action is waiting for the player to allow
     * (or refuse) writes. Answer with [answerWriteConsent]; until then actions stay queued.
     */
    @Volatile var onWriteConsentNeeded: (() -> Unit)? = null

    @Volatile private var consentAsked = false

    /**
     * Called on this thread when the game's save data may have changed on disk: the
     * save file's size or time changed (checked every [SAVE_CHECK_FRAMES]), or a save
     * state was written. Used to copy saves out to the save folder.
     */
    @Volatile var onSaveDataChanged: (() -> Unit)? = null

    /** Called on this thread as it ends, after the core is unloaded (its save written): every time, even after a failure. */
    @Volatile var onStopped: (() -> Unit)? = null

    /** Where Auto save writes the state when the game stops or leaves the screen; null is off. Ignored in hardcore. */
    @Volatile var autoSavePath: String? = null

    /** A state loaded once as the game starts (Auto load); null or missing file is a normal start. Ignored in hardcore. */
    @Volatile var autoLoadPath: String? = null

    @Volatile private var autoSaveRequested = false

    /** Thread-safe; writes [autoSavePath] on the emu thread, even while paused. */
    fun requestAutoSave() {
        if (autoSavePath != null) autoSaveRequested = true
    }

    /** Frames the core has run since the game started, fast-forwarded ones included; read by the performance overlay. */
    @Volatile var framesRun = 0L
        private set

    private val saveFile = File(savePath)
    private var saveSeen = 0L to 0L
    private var framesSinceSaveCheck = 0

    private var framesSinceSnapshot = 0
    private var scriptLoadedForPack: PackManifest? = null
    private var scriptActive = false
    /** Non-null when the pack's `probe()` turned this ROM down: why (maybe ""). Its scripts then stay unloaded. */
    private var unsupportedReason: String? = null

    private var gameScriptLoadedForPack: PackManifest? = null
    private var gameFrameHook = false
    private var gameWideHook = false
    private var wideRequested = WideView.OFF
    private val wideFallback = WideFallback()
    private var wideFellBack = false
    private var wideProbed = WideView.OFF
    private var gameErrorLogCountdown = 0

    @Volatile private var uiState: Map<String, Any?> = emptyMap()
    @Volatile private var uiStateChanged = true
    @Volatile private var snapshotRequested = false
    private val pendingCalls = ConcurrentLinkedQueue<Pair<String, List<Any?>>>()

    override fun run() {
        // Above the UI and companion work: on a device with two fast cores this keeps the frame loop (and the speaker it
        // feeds) from being pushed onto a slow core or behind other threads. Same level Android gives display work.
        runCatching { Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_DISPLAY) }
        try {
            if (running) play()
        } finally {
            stateRequests.cancelRemaining()
            if (loaded) {
                gameView.frameBuffer = null
                LuaScript.unload()
                NativeCore.unloadGameScript()
                runCatching { audioOut.stop() }
                RetroAchievements.gameStopped()
                NativeCore.unload()
            }
            audioOut.release()
            snapshotWorker.shutdown() // a snapshot already queued still reaches the screen
            onStopped?.invoke()
        }
    }

    private fun play() {
        loaded = loadCore()
        if (!loaded) return
        saveSeen = saveFile.length() to saveFile.lastModified()
        RetroAchievements.gameStarted(hardcore, File(saveFile.parentFile, AchievementList.FILE_NAME))

        gameView.setVideoSize(NativeCore.videoWidth(), NativeCore.videoHeight())
        gameView.frameBuffer = NativeCore.videoBuffer()
        audioOut.start()
        loadAutoState()
        if (!enforceCheatLock()) applyCheats()
        rewindOn = rewindEnabled && !hardcore
        if (rewindOn) NativeCore.setRewind(REWIND_FRAMES)

        var nextFrameAt = System.nanoTime()
        var audioPaused = false
        val pauseGate = PauseGate(RetroAchievements::canPause)
        var wasRewinding = false
        while (running) {
            enforceCheatLock()
            stateRequests.service(::performState)
            if (activePack != null) writeGuard.resolve { ok ->
                writePermission = if (ok) WritePermission.ALLOWED else WritePermission.DENIED
                if (!ok) {
                    pendingCalls.clear()
                    onSafetyFailure?.invoke()
                }
                requestSnapshot()
            }
            if (autoSaveRequested && framesRun > 0) writeAutoState()
            if (away || pauseGate.pauseNow(paused || awaitingConsent)) {
                if (!audioPaused) {
                    audioPaused = true
                    audioOut.pause() // what is queued waits for the game instead of playing on after it stopped
                }
                // Taps on the companion screen still get their data while the game is paused.
                val pack = activePack
                syncGameScriptForPack(pack)
                if (snapshotRequested) serviceCompanion(pack)
                RetroAchievements.paused()
                Thread.sleep(16)
                nextFrameAt = System.nanoTime()
                continue
            }
            if (audioPaused) {
                audioPaused = false
                if (!wasRewinding) audioOut.resume() // still rewinding: the speaker stays quiet until it ends
            }

            // Rewinding plays each earlier frame forward again; its sound is that frame's, so it is dropped.
            val rewinding = rewindOn && input.rewind()
            if (rewinding != wasRewinding) {
                wasRewinding = rewinding
                if (rewinding) {
                    audioOut.pause()
                } else {
                    audioOut.resume()
                    RetroAchievements.timeJumped()
                }
            }
            val fastForward = input.fastForward()
            val speed = if (fastForward && !hardcore && !rewinding) ffMultiplier.coerceAtLeast(2) else 1

            applyWide()
            applyLighting()
            repeat(speed) {
                enforceCheatLock()
                if (rewinding) {
                    // Back to where an earlier frame started, then run it: the picture is [rewindMultiplier] frames
                    // earlier. With no history left the game holds still on its oldest frame.
                    var stepped = false
                    repeat(rewindMultiplier.coerceIn(1, MAX_REWIND_SPEED)) { if (NativeCore.rewindStep()) stepped = true }
                    if (!stepped) return@repeat
                    NativeCore.runFrame(input.keys(), false)
                    framesRun++
                    audioOut.discard()
                    return@repeat
                }
                if (rewindOn) NativeCore.rewindPush()
                val allowPackConfirm = activePack != null && GameScriptAccess.mayWrite(GameScriptAccess.effective(writeAccess, hardcore))
                NativeCore.runFrame(input.keys(), allowPackConfirm)
                framesRun++
                runGameFrame()
                RetroAchievements.frame()
                audioOut.pump(speed)
            }
            if (rewinding) RetroAchievements.paused() // replayed frames are not new progress
            if (lightingRequested) {
                NativeCore.layerWorld(world)
                gameView.setWorld(world[0], world[1])
            }
            gameView.postFrame()

            serviceCompanion(activePack)
            checkSaveFile()

            nextFrameAt += frameNanos / speed
            val sleepNanos = nextFrameAt - System.nanoTime()
            if (sleepNanos > 0) {
                Thread.sleep(sleepNanos / 1_000_000, (sleepNanos % 1_000_000).toInt())
            } else {
                nextFrameAt = System.nanoTime()
            }
        }

        while (stateRequests.service(::performState)) Unit
        if (framesRun > 0) writeAutoState() // never replace a save on a cancelled startup
    }

    /**
     * Between frames: while Ambient is on, the pack's look (game.lua's `ambient()`, asked again every
     * [LOOK_EVERY_FRAMES] so it can follow the place), and the layer probe whenever that look's light needs depth.
     */
    private fun applyLighting() {
        if (ambientOn && ambientAvailable) {
            if (framesRun - lookCheckedAt >= LOOK_EVERY_FRAMES) {
                lookCheckedAt = framesRun
                when (NativeCore.gameAmbient(lookValues)) {
                    1 -> AmbientLook(lookValues.copyOf()).let { if (it != look) { look = it; gameView.setLook(it) } }
                    0 -> if (look != null) { look = null; gameView.setLook(null) }
                    // -1, an error: the last good look stays (five in a row switch game.lua off)
                }
            }
        } else if (look != null) {
            look = null
            gameView.setLook(null)
        }
        val wanted = look?.needsDepth == true
        if (wanted == lightingRequested) return
        lightingRequested = wanted
        gameView.setDepthLighting(NativeCore.setLayerDepth(wanted))
    }

    /** mGBA writes the save file itself shortly after the game saves; notice when it has. */
    private fun checkSaveFile() {
        if (++framesSinceSaveCheck < SAVE_CHECK_FRAMES) return
        framesSinceSaveCheck = 0
        val now = saveFile.length() to saveFile.lastModified()
        if (now != saveSeen) {
            saveSeen = now
            onSaveDataChanged?.invoke()
        }
    }

    /** In its own frame so nothing in [run] keeps the ROM reachable once the core has copied it. */
    private fun loadCore(): Boolean {
        val rom = romBytes ?: return false
        romBytes = null
        val result = NativeCore.load(rom, savePath)
        saveOpenFailed = result == NativeCore.SAVE_ERROR
        return result == NativeCore.LOADED
    }

    private fun applyCheats() {
        val gameDir = saveFile.parentFile ?: return
        var rejected = false
        for ((source, lines) in GameCheats(gameDir, cheatGeneration).groups()) {
            if (enforceCheatLock()) break
            if (!NativeCore.addCheatSet(lines.toTypedArray())) {
                Log.w(TAG, "mGBA rejected cheats from $source")
                rejected = true
            }
        }
        if (rejected) onCheatsRejected?.invoke()
    }

    private fun enforceCheatLock(): Boolean {
        if (!cheatLockApplied && (hardcore || cheatLockRequested)) {
            NativeCore.blockCheats()
            cheatLockApplied = true
        }
        return cheatLockApplied
    }

    /**
     * Hands UI state and queued taps to the pack's script, then builds a snapshot
     * every `tickHz`, or right away after a tap so the screen reacts quickly.
     */
    private fun serviceCompanion(pack: PackManifest?) {
        syncScriptForPack(pack)
        pack ?: return
        var due = false
        if (snapshotRequested) {
            snapshotRequested = false
            if (scriptActive) {
                if (uiStateChanged) {
                    uiStateChanged = false
                    LuaScript.setUi(uiState)
                }
                val access = GameScriptAccess.effective(writeAccess, hardcore)
                while (pack === activePack) {
                    if (access == WriteAccess.ASK) {
                        // The pack may write: nothing runs until the player has answered.
                        if (!writeGuard.pending && pendingCalls.isNotEmpty() && !consentAsked) {
                            consentAsked = true
                            onWriteConsentNeeded?.invoke()
                        }
                        break
                    }
                    val (name, args) = pendingCalls.poll() ?: break
                    val mayWrite = GameScriptAccess.mayWrite(access)
                    val result = LuaScript.call(name, args, mayWrite)
                    if (result != null) {
                        onActionResult?.invoke(result)
                    } else {
                        LuaScript.lastError()?.let { Log.w(TAG, "actions.$name(): $it") }
                    }
                }
            } else {
                pendingCalls.clear()
            }
            due = true
        }
        framesSinceSnapshot++
        val interval = (60 / pack.tickHz).coerceAtLeast(1)
        if (due || framesSinceSnapshot >= interval) {
            framesSinceSnapshot = 0
            val pending = CompanionSnapshot.gather(pack, NativeCoreMemoryReader, NativeCore.frameCounter(), scriptActive, WideState(wideMode, wideAvailable), ambientOn, ambientAvailable, writePermission, unsupportedReason)
            deliverSnapshot(pending)
        }
    }

    // Snapshots are finished (the script's JSON parsed) on one worker thread, newest first: a snapshot is the whole
    // screen's state, so one still waiting is replaced by a newer one rather than parsed for nothing.
    private val latestSnapshot = AtomicReference<CompanionSnapshot.Pending?>(null)
    private val snapshotWorker = Executors.newSingleThreadExecutor { task -> Thread(task, "gbaduo-snapshot").apply { isDaemon = true } }

    private fun deliverSnapshot(pending: CompanionSnapshot.Pending) {
        if (latestSnapshot.getAndSet(pending) != null) return // the worker's queued task will take this one
        runCatching {
            snapshotWorker.execute {
                val next = latestSnapshot.getAndSet(null) ?: return@execute
                val snapshot = runCatching { next.finish() }.getOrElse { e -> Log.w(TAG, "snapshot: $e"); return@execute }
                onSnapshot?.invoke(snapshot)
            }
        }.onFailure { latestSnapshot.set(null) } // shut down: the game is ending
    }

    /** Thread-safe: the next frame builds a fresh snapshot for the companion screen (a built-in value changed). */
    fun requestSnapshot() {
        snapshotRequested = true
    }

    /** Thread-safe: the companion screen's UI state changed (the script sees it as `ui`). */
    fun setUiState(state: Map<String, Any?>) {
        uiState = state
        uiStateChanged = true
        snapshotRequested = true
    }

    /** One path for remembered grants and new answers. Never publish ALLOWED before
     * the rollback state, and for new grants the preference, are both on disk. */
    fun answerWriteConsent(access: WriteAccess, safetyState: (() -> File)? = null, remember: () -> Unit = {}) {
        if (access == WriteAccess.ALLOWED) {
            val target = requireNotNull(safetyState)
            writeGuard.request(access) {
                if (hardcore || !StateFiles.write(target(), NativeCore.serializeState())) false
                else {
                    remember()
                    true
                }
            }
        } else writeGuard.request(access)
        consentAsked = false
        snapshotRequested = true
    }

    /** Thread-safe: queues a call to the script's `actions.<name>(args...)`, run before the next snapshot. */
    fun callAction(name: String, args: List<Any?>) {
        if (activePack == null) return
        pendingCalls += name to args
        snapshotRequested = true
    }

    /** Loads/unloads the pack's Lua script (if any) exactly once per pack change, on this thread. */
    private fun syncScriptForPack(pack: PackManifest?) {
        if (pack === scriptLoadedForPack) return
        scriptLoadedForPack = pack
        scriptActive = false
        unsupportedReason = null
        LuaScript.unload()

        // Before either script loads (game.lua comes after this): which of the pack's builds this ROM is.
        val variant = pack?.let { selectVariant(it) }
        NativeCore.setGameVariant(variant?.id)
        if (pack != null && pack.variants.isNotEmpty()) Log.i(TAG, "pack '${pack.id}' variant: ${variant?.id ?: "none fits"}")

        val scriptFile = pack?.scriptFile ?: return
        val packDir = activePackDir ?: return
        val source = runCatching { File(packDir, scriptFile).readText() }.getOrNull() ?: return
        scriptActive = LuaScript.load(source, packDir.absolutePath)
        if (scriptActive) {
            val unsupported = LuaScript.probe()
            if (unsupported != null) {
                // Wrong region, revision or a patched ROM the pack can't read: show why, not garbage.
                Log.i(TAG, "pack '${pack.id}' does not support this ROM: $unsupported")
                unsupportedReason = unsupported
                scriptActive = false
                LuaScript.unload()
                return
            }
            // A fresh Lua state has no `ui` yet.
            uiStateChanged = false
            LuaScript.setUi(uiState)
        }
    }

    private fun selectVariant(pack: PackManifest): PackVariant? {
        if (pack.variants.isEmpty()) return null
        val code = NativeCore.gameCode()
        return pack.variantFor(code, RomVersion.of(code, NativeCore::rawRead8), NativeCore.crc32())
    }

    /** Loads/unloads the pack's game.lua (if any) once per pack change, on this thread. */
    private fun syncGameScriptForPack(pack: PackManifest?) {
        if (pack === gameScriptLoadedForPack) return
        gameScriptLoadedForPack = pack
        gameFrameHook = false
        gameWideHook = false
        wideAvailable = false
        ambientAvailable = false
        lookCheckedAt = Long.MIN_VALUE / 2
        NativeCore.unloadGameScript()

        // main.lua's probe() decides for the whole pack: no wide view or game hooks on a ROM it turned down.
        syncScriptForPack(pack)
        if (unsupportedReason != null) return
        val file = pack?.gameScriptFile ?: return
        val packDir = activePackDir ?: return
        val source = runCatching { File(packDir, file).readText() }.getOrNull() ?: return
        if (!NativeCore.loadGameScript(source, packDir.absolutePath)) {
            Log.w(TAG, "game.lua did not load: ${NativeCore.lastGameError()}")
            return
        }
        gameFrameHook = NativeCore.gameHas("frame")
        gameWideHook = NativeCore.gameHas("wide")
        ambientAvailable = NativeCore.gameHas("ambient")
        wideAvailable = gameWideHook
    }

    /**
     * Between frames: the picture size the core should draw. Wide only while the player has it on and
     * game.lua defines `wide()` and there is a world to show ([WideFallback]); otherwise the game's own 240x160. A wide picture is its own shape, so while it
     * is on the aspect ratio setting steps aside (square pixels, whatever Settings says).
     */
    private fun applyWide() {
        syncGameScriptForPack(activePack)
        val target = wideTarget()
        if (target == WideView.OFF) {
            wideFallback.reset()
        } else {
            wideFallback.step(NativeCore.wideShown(), NativeCore.wideCoverage(), NativeCore.wideMatch())
        }
        if (target != wideProbed) {
            wideProbed = target
            NativeCore.setWideProbe(if (target == WideView.OFF) 0 else target.width, if (target == WideView.OFF) 0 else target.height)
        }
        if (wideFallback.active != wideFellBack) {
            wideFellBack = wideFallback.active
            Log.i(TAG, "wide view ${if (wideFellBack) "fell back" else "back"}: shown=${NativeCore.wideShown()} coverage=${NativeCore.wideCoverage()} match=${NativeCore.wideMatch()}")
        }
        val wanted = if (wideFallback.active) WideView.OFF else target
        gameView.setSizeZoom(target != WideView.OFF)
        if (wanted == wideRequested) return
        wideRequested = wanted
        NativeCore.setWide(wanted.width, wanted.height)
        gameView.setVideoSize(NativeCore.videoWidth(), NativeCore.videoHeight())
        val wide = NativeCore.videoWidth() > WideView.FRAME_WIDTH || NativeCore.videoHeight() > WideView.FRAME_HEIGHT
        gameView.setAspectOverride(if (wide) AspectRatio.ORIGINAL else null)
    }

    // [wideTarget]'s inputs last time; the size is worked out again only when one of them changes.
    private var wideKeyMode: WideMode? = null
    private var wideKeyHook = false
    private var wideKeyW = -1
    private var wideKeyH = -1
    private var wideKeyInteger = false
    private var wideKeyTarget = WideView.OFF

    /** [WideView.wantedSize] for now, without a new object every frame (its inputs change only with a setting). */
    private fun wideTarget(): WideSize {
        val mode = wideMode
        val w = gameView.surfaceWidth
        val h = gameView.surfaceHeight
        val integer = gameView.integerScaling
        if (mode != wideKeyMode || gameWideHook != wideKeyHook || w != wideKeyW || h != wideKeyH || integer != wideKeyInteger) {
            wideKeyMode = mode
            wideKeyHook = gameWideHook
            wideKeyW = w
            wideKeyH = h
            wideKeyInteger = integer
            wideKeyTarget = WideView.wantedSize(mode, gameWideHook, w, h, integer)
        }
        return wideKeyTarget
    }

    /** After each emulated frame: game.lua's `frame()`, which may change the game once the player has allowed it. */
    private fun runGameFrame() {
        syncGameScriptForPack(activePack)
        if (!gameFrameHook || activePack == null) return
        val access = GameScriptAccess.effective(writeAccess, hardcore)
        if (!writeGuard.pending && GameScriptAccess.needsConsent(access, hasFrameHook = true, alreadyAsked = consentAsked)) {
            consentAsked = true
            onWriteConsentNeeded?.invoke()
        }
        val mayWrite = GameScriptAccess.mayWrite(access)
        val width = NativeCore.videoWidth()
        val height = NativeCore.videoHeight()
        val left = ((width - GBA_FRAME_WIDTH) / 2).coerceAtLeast(0)
        val top = ((height - GBA_FRAME_HEIGHT) / 2).coerceAtLeast(0)
        if (!NativeCore.gameFrame(NativeCore.frameCounter(), width, height, left, top, mayWrite) && gameErrorLogCountdown-- <= 0) {
            gameErrorLogCountdown = GAME_ERROR_LOG_FRAMES
            Log.w(TAG, "game.lua frame(): ${NativeCore.lastGameError()}")
        }
    }

    private fun loadAutoState() {
        val path = autoLoadPath?.takeIf { !hardcore && File(it).isFile } ?: return
        if (!NativeCore.loadState(path)) Log.w(TAG, "could not load the auto state")
    }

    /** Written beside the target and renamed over it, so a failed or interrupted write never leaves a half state. */
    private fun writeAutoState() {
        autoSaveRequested = false
        val path = autoSavePath?.takeIf { !hardcore } ?: return
        if (!StateFiles.write(File(path), NativeCore.serializeState())) Log.w(TAG, "could not save the auto state")
    }

    /** Completed on the emulator thread, or rejected immediately when full/closing. */
    fun requestState(path: String, save: Boolean, onDone: ((Boolean) -> Unit)? = null) {
        stateRequests.submit(path, save) { ok ->
            try { onDone?.invoke(ok) } catch (e: Exception) { Log.w(TAG, "State callback failed", e) }
        }
    }

    private fun performState(path: String, save: Boolean): Boolean {
        if (hardcore) return false
        val ok = if (save) StateFiles.write(File(path), NativeCore.serializeState(), keepPrevious = true)
            else NativeCore.loadState(path)
        lastStateResult = ok
        if (save && ok) onSaveDataChanged?.invoke()
        if (!save && ok) {
            // A restored slot starts a new timeline. Never rewind into the previous one.
            if (rewindOn) NativeCore.setRewind(REWIND_FRAMES)
            RetroAchievements.timeJumped()
            requestSnapshot()
        }
        return ok
    }

    fun shutdown() {
        stateRequests.close()
        running = false
    }

    private companion object {
        const val TAG = "EmuThread"

        /** About every 3 seconds. */
        const val SAVE_CHECK_FRAMES = 180

        /** How far back rewind goes: one state per frame, about 15 seconds. */
        const val REWIND_FRAMES = 900

        const val MAX_REWIND_SPEED = 4

        /** Four times a second: the pack's look follows the place (indoors, a cave) without a call every frame. */
        const val LOOK_EVERY_FRAMES = 15

        /** game.lua errors are logged at most this often (5 seconds). */
        const val GAME_ERROR_LOG_FRAMES = 300

        const val GBA_FRAME_WIDTH = 240
        const val GBA_FRAME_HEIGHT = 160
    }
}
