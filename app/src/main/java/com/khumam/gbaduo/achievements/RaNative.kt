package com.khumam.gbaduo.achievements

import com.khumam.gbaduo.emu.NativeCore

/** JNI bindings to achievements.c (the rcheevos rc_client). Use through [RetroAchievements]. */
internal object RaNative {
    init {
        NativeCore // loads libgbaduo
    }

    external fun init(): Boolean
    external fun userAgentClause(): String
    external fun loginWithPassword(username: String, password: String)
    external fun loginWithToken(username: String, token: String)
    external fun logout()

    /** Emu thread, after NativeCore.load: hashes the ROM and starts a session, in rcheevos' hardcore mode or not. */
    external fun loadGame(hardcore: Boolean): Boolean
    external fun unloadGame()

    /** Emu thread, after every emulated frame. */
    external fun doFrame()

    /** Emu thread, after a rewind or a loaded state: achievement progress starts over. */
    external fun reset()

    /** Emu thread: may the game pause now? Always yes unless the session is hardcore. */
    external fun canPause(): Boolean

    /**
     * The loaded game's achievements, six strings each (see [AchievementList.fromNative]); null with
     * no game loaded. Any thread, but not while the game is being loaded or unloaded.
     */
    external fun achievements(): Array<String>?

    /** While paused: keeps the session alive and retries queued unlocks. */
    external fun idle()

    /** Answers a [RetroAchievements.serverCall]; [body] null = failed / timed out. */
    external fun serverResponse(handle: Long, body: ByteArray?, status: Int)
}
