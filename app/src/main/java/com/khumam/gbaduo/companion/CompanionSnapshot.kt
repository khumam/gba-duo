package com.khumam.gbaduo.companion

/**
 * Builds the value tree handed to the widget renderer each tick: the pack's
 * JSON-only `values` (flat `Long`s) plus the built-ins `_frameCounter`, `_wide` and `_wideLabel` ([WideControl]), `_ambient` and `_ambientLabel` ([AmbientControl]), `_writePerm` and `_writePermLabel` ([WritePermissionControl]), with the
 * active Lua script's `update()` result merged on top (Lua wins on key clash,
 * per the design spec) when a script is loaded for this pack.
 */
object CompanionSnapshot {
    const val FRAME_COUNTER_KEY = "_frameCounter"

    /** Set (alone) when the pack's `probe()` doesn't support the running ROM: why, maybe "". */
    const val UNSUPPORTED_KEY = "_unsupported"

    /** With [UNSUPPORTED_KEY]: the id of the pack that said so (a late snapshot must not hit a newly assigned pack). */
    const val UNSUPPORTED_PACK_KEY = "_unsupportedPack"

    /** [gather] then [Pending.finish] on the same thread. */
    fun build(
        manifest: PackManifest,
        memory: MemoryReader,
        frameCounter: Long,
        scriptLoaded: Boolean,
        wide: WideState = WideState.NONE,
        ambient: Boolean = false,
        ambientAvailable: Boolean = true,
        writePermission: WritePermission = WritePermission.NONE,
        unsupported: String? = null,
    ): Map<String, Any?> =
        gather(manifest, memory, frameCounter, scriptLoaded, wide, ambient, ambientAvailable, writePermission, unsupported).finish()

    /**
     * The part of a snapshot that must happen between frames (emu thread): memory reads and the script's `update()`.
     * The script's result stays raw JSON; [Pending.finish] turns it into the tree, on any thread, so a big table's
     * parsing doesn't cost the game a frame.
     */
    fun gather(
        manifest: PackManifest,
        memory: MemoryReader,
        frameCounter: Long,
        scriptLoaded: Boolean,
        wide: WideState = WideState.NONE,
        ambient: Boolean = false,
        ambientAvailable: Boolean = true,
        writePermission: WritePermission = WritePermission.NONE,
        unsupported: String? = null,
    ): Pending {
        // The pack's probe() turned this ROM down: nothing it reads would be right, so only say why.
        if (unsupported != null) {
            return Pending(mutableMapOf(UNSUPPORTED_KEY to unsupported, UNSUPPORTED_PACK_KEY to manifest.id), null)
        }
        val values: MutableMap<String, Any?> = ValuesReader.readAll(manifest.values, memory).toMutableMap()
        values[FRAME_COUNTER_KEY] = frameCounter
        WideControl.put(values, wide)
        AmbientControl.put(values, ambient, ambientAvailable)
        WritePermissionControl.put(values, writePermission)
        var json: String? = null
        if (scriptLoaded) {
            json = LuaScript.tickJson()
            // The error belongs to this tick: read it now, on the script's thread.
            if (json == null) values["_scriptError"] = LuaScript.lastError()
        }
        return Pending(values, json)
    }

    /** A snapshot whose script result (if any) is still JSON. */
    class Pending internal constructor(
        private val values: MutableMap<String, Any?>,
        private val scriptJson: String?,
    ) {
        /** The finished snapshot: the script's table merged on top (Lua wins on key clash). Call once. */
        fun finish(): Map<String, Any?> {
            val json = scriptJson ?: return values
            val scripted = LuaScript.parse(json)
            if (scripted != null) {
                values.putAll(scripted)
            } else {
                // As before: update() ran, but its result isn't a table; there is no script error to report.
                values["_scriptError"] = null
            }
            return values
        }
    }
}
