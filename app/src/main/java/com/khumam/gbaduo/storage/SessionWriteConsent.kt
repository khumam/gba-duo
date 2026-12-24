package com.khumam.gbaduo.storage

/** One pack and fingerprint per player. A stale grant on disk cannot undo a denial. */
internal class SessionWriteConsent(
    private val read: () -> Boolean?,
    private val persist: (Boolean) -> Unit,
) {
    private var denied = false
    private var retry = false
    private var generation = 0L

    @Synchronized fun current(): Boolean? = if (denied) false else read()

    @Synchronized fun deny(): Boolean {
        generation++
        denied = true
        retry = true
        return retryDenial()
    }

    @Synchronized fun retryDenial(): Boolean {
        if (retry) {
            try {
                persist(false)
                retry = false
            } catch (_: Exception) {
                return false
            }
        }
        return true
    }

    /** The emulator calls this only after the recovery state is durable. */
    @Synchronized fun prepareGrant(): () -> Unit {
        val expected = ++generation
        return {
            synchronized(this) {
                check(expected == generation) { "Superseded pack permission" }
                persist(true)
                denied = false
                retry = false
            }
        }
    }
}
