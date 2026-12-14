package com.khumam.gbaduo.emu

/**
 * Holds a requested pause back until [allowed] says yes. In hardcore, rcheevos refuses a pause that comes too soon
 * after the last one, so pausing over and over can't be used as slow motion; the game runs on for those few frames.
 * In softcore it always says yes, so a pause is immediate.
 */
class PauseGate(private val allowed: () -> Boolean) {
    private var holding = false

    /** Once a loop, on the emu thread: should the game stand still now? [allowed] is asked until it agrees, once. */
    fun pauseNow(requested: Boolean): Boolean {
        holding = requested && (holding || allowed())
        return holding
    }
}
