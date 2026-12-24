package com.khumam.gbaduo.player

import android.app.Dialog
import android.content.Context
import android.widget.Toast
import android.os.Handler
import android.os.Looper
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.AchievementList
import com.khumam.gbaduo.emu.EmuThread
import com.khumam.gbaduo.emu.ShaderChoice
import com.khumam.gbaduo.emu.ShaderPreset
import com.khumam.gbaduo.emu.TiltShift
import java.text.DateFormat
import java.util.Date

/** Pause-and-choose overlay: save/load state slots, fast-forward and rewind speed, shader, tilt-shift, integer scaling, quit. */
class QuickMenu(
    private val context: Context,
    private val emu: EmuThread,
    private val states: SaveStates,
    initialShader: ShaderChoice,
    initialTilt: TiltShift,
    initialIntegerScaling: Boolean,
    private val hardcore: Boolean,
    private val onSetFfSpeed: (Int) -> Unit,
    private val onSetRewindSpeed: (Int) -> Unit,
    private val onSetShader: (ShaderChoice) -> Unit,
    private val onSetTiltShift: (TiltShift) -> Unit,
    private val onSetIntegerScaling: (Boolean) -> Unit,
    private val onQuit: () -> Unit,
    /** The running game's RetroAchievements list; null when there is none to show. */
    private val achievements: () -> AchievementList? = { null },
) {
    private var ffSpeed = 2
    private var rewindSpeed = 1
    private var shader = initialShader
    private var tilt = initialTilt
    private var integerScaling = initialIntegerScaling
    private var dialog: Dialog? = null

    /** Resolve this when opening the menu, since a sync can recover during play. */
    var retrySync: (() -> Unit)? = null
    var syncFailed: () -> Boolean = { false }

    var onShowCompanion: (() -> Unit)? = null

    /** True while the menu (or its slot picker) is open; it has input focus then. */
    val isShowing: Boolean get() = dialog?.isShowing == true

    fun show() {
        emu.paused = true
        // Hardcore mode leaves out save state, load state, fast-forward and rewind.
        val entries = buildList<Pair<String, () -> Unit>> {
            add(context.getString(R.string.resume) to { emu.paused = false })
            onShowCompanion?.let { show -> add(context.getString(R.string.companion_show) to show) }   // it keeps the game paused
            if (!hardcore) {
                add(context.getString(R.string.save_state) to { showSlotPicker(save = true) })
                add(context.getString(R.string.load_state) to { showSlotPicker(save = false) })
                add(context.getString(R.string.ff_speed, ffSpeed) to ::cycleFfSpeed)
                if (emu.rewindEnabled) add(context.getString(R.string.rewind_speed, rewindSpeed) to ::cycleRewindSpeed)
            }
            achievements()?.takeIf { it.items.isNotEmpty() }?.let { list ->
                add(context.getString(R.string.achievements_menu, list.unlocked, list.items.size) to {
                    dialog = showAchievements(context, list, onClose = ::show)   // still paused; B comes back here
                })
            }
            add(context.getString(R.string.shader_label, shader.displayName) to ::cycleShader)
            add(context.getString(R.string.tilt_label, tilt.displayName) to ::cycleTiltShift)
            add(context.getString(if (integerScaling) R.string.scale_label_on else R.string.scale_label_off) to ::toggleIntegerScaling)
            if (syncFailed()) retrySync?.let { retry ->
                add(context.getString(R.string.sync_retry) to { retry(); emu.paused = false })
            }
            add(context.getString(R.string.quit) to onQuit)
        }

        dialog = PixelMenuDialog(context, context.getString(R.string.quick_menu_title), entries)
            .apply { setOnCancelListener { emu.paused = false } }
            .also { it.show() }
    }

    private fun cycleFfSpeed() {
        ffSpeed = when (ffSpeed) { 2 -> 3; 3 -> 4; else -> 2 }
        onSetFfSpeed(ffSpeed)
        emu.paused = false
    }

    private fun cycleRewindSpeed() {
        rewindSpeed = rewindSpeed % 4 + 1
        onSetRewindSpeed(rewindSpeed)
        emu.paused = false
    }

    private fun cycleShader() {
        // The built-ins cycle in order; from a library shader the next step is the first built-in.
        shader = ShaderChoice.Builtin((shader as? ShaderChoice.Builtin)?.let { ShaderPreset.next(it.preset) } ?: ShaderPreset.entries.first())
        onSetShader(shader)
        emu.paused = false
    }

    private fun cycleTiltShift() {
        val all = TiltShift.entries
        tilt = all[(all.indexOf(tilt) + 1) % all.size]
        onSetTiltShift(tilt)
        emu.paused = false
    }

    private fun toggleIntegerScaling() {
        integerScaling = !integerScaling
        onSetIntegerScaling(integerScaling)
        emu.paused = false
    }

    private fun showSlotPicker(save: Boolean) {
        val df = DateFormat.getDateTimeInstance()
        val labels = (1..9).map { slot ->
            if (states.slotExists(slot)) context.getString(R.string.slot_n, slot) + " — ${df.format(Date(states.slotModified(slot)))}"
            else context.getString(R.string.slot_empty, slot)
        }.toMutableList()
        val paths = (1..9).map { states.slotPath(it) }.toMutableList()
        // After slot 9: the state Auto save writes when the game is left. Saving here overwrites it.
        states.auto?.let {
            labels += context.getString(R.string.state_auto, df.format(Date(it.lastModified())))
            paths += it.absolutePath
        }
        // Loading only: the state made before a companion pack first changed the game.
        if (!save) states.beforePackWrite?.let {
            labels += context.getString(R.string.state_before_pack, df.format(Date(it.lastModified())))
            paths += it.absolutePath
        }

        if (!save) {
            fun recovery(label: String, file: java.io.File?) {
                if (file == null) return
                labels += "$label — ${df.format(Date(file.lastModified()))}"
                paths += file.absolutePath
            }
            recovery(context.getString(R.string.state_pack_session), states.sessionPack)
            for (slot in 1..9) recovery(context.getString(R.string.state_previous_slot, slot), states.backup(slot))
            recovery(context.getString(R.string.state_previous_auto), states.autoBackup)
        }

        val rows = labels.mapIndexed { which, label ->
            label to {
                emu.requestState(paths[which], save) { ok ->
                    val message = when {
                        save && ok -> R.string.state_save_ok
                        save -> R.string.state_save_error
                        ok -> R.string.state_load_ok
                        else -> R.string.state_load_error
                    }
                    Handler(Looper.getMainLooper()).post {
                        Toast.makeText(context.applicationContext, message, Toast.LENGTH_SHORT).show()
                    }
                }
                emu.paused = false
            }
        }
        val title = context.getString(if (save) R.string.save_state else R.string.load_state)
        dialog = PixelMenuDialog(context, title, rows)
            .apply { setOnCancelListener { emu.paused = false } }
            .also { it.show() }
    }
}
