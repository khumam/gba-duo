package com.khumam.gbaduo.emu

import com.khumam.gbaduo.emu.EmuThread.WriteAccess
import java.util.concurrent.atomic.AtomicReference

/** A requested grant stays read-only until the emulator has committed its rollback state.
 * Replacing a pending request (for example, revoking access) invalidates its result. */
internal class PackWriteGuard {
    private class Decision(val access: WriteAccess, val prepare: (() -> Boolean)? = null)
    private val decision = AtomicReference(Decision(WriteAccess.NONE))
    val access: WriteAccess get() = decision.get().access

    fun request(access: WriteAccess, prepare: (() -> Boolean)? = null) {
        decision.set(if (access == WriteAccess.ALLOWED) Decision(WriteAccess.ASK, requireNotNull(prepare))
            else Decision(access))
    }

    /** Called on the emulator thread before a frame or action, even while paused. */
    fun resolve(onResolved: (Boolean) -> Unit) {
        val current = decision.get()
        val prepare = current.prepare ?: return
        val ok = try { prepare() } catch (_: Exception) { false }
        val result = Decision(if (ok) WriteAccess.ALLOWED else WriteAccess.NONE)
        if (decision.compareAndSet(current, result)) onResolved(ok)
    }

    val pending: Boolean get() = decision.get().prepare != null
}
