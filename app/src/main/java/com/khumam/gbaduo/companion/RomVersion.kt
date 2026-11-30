package com.khumam.gbaduo.companion

/**
 * The cartridge header's software version byte (0 = 1.0, 1 = 1.1 / Rev 1), which tells revisions of one game code
 * apart: GBA at 0x080000BC, GB/GBC at 0x014C. The same byte script.c gives packs as `game.version`.
 */
object RomVersion {
    private const val GBA_ADDRESS = 0x080000BCL
    private const val GB_ADDRESS = 0x014CL

    /** [gameCode] as mGBA reports it (GB codes start "DMG-" / "CGB-"); [read8] reads the bus. */
    fun of(gameCode: String, read8: (Long) -> Int): Int {
        val gb = gameCode.startsWith("DMG-") || gameCode.startsWith("CGB-")
        return read8(if (gb) GB_ADDRESS else GBA_ADDRESS) and 0xFF
    }
}
