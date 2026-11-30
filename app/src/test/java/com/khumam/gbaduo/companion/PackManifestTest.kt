package com.khumam.gbaduo.companion

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PackManifestTest {

    private val validJson = """
        {
          "id": "demo-pipeline",
          "name": "Pipeline Demo",
          "version": "1.0.0",
          "author": "khumam",
          "formatVersion": 1,
          "match": { "gameCode": ["BPRE", "BPGE"], "crc32": ["0x1A2B3C4D"] },
          "tickHz": 4,
          "layout": "layout.json",
          "values": {
            "money": { "addr": "0x02025F24", "type": "u32" },
            "rupees": { "ptr": "0x03001000", "offset": 16, "type": "u16", "mask": "0x0FFF", "shift": 2 }
          }
        }
    """.trimIndent()

    @Test
    fun parsesAllFields() {
        val manifest = PackManifest.parse(validJson)
        assertEquals("demo-pipeline", manifest.id)
        assertEquals("Pipeline Demo", manifest.name)
        assertEquals(listOf("BPRE", "BPGE"), manifest.gameCodes)
        assertEquals(listOf(0x1A2B3C4DL), manifest.crc32s)
        assertEquals(4, manifest.tickHz)
        assertEquals("layout.json", manifest.layoutFile)

        val money = manifest.values.getValue("money")
        assertEquals(0x02025F24L, money.addr)
        assertEquals("u32", money.type)

        val rupees = manifest.values.getValue("rupees")
        assertEquals(0x03001000L, rupees.ptr)
        assertEquals(16, rupees.offset)
        assertEquals(0x0FFFL, rupees.mask)
        assertEquals(2, rupees.shift)
    }

    @Test
    fun scriptFieldIsOptional() {
        assertEquals(null, PackManifest.parse(validJson).scriptFile)
        val withScript = PackManifest.parse(validJson.replace("\"layout\"", "\"script\": \"main.lua\", \"layout\""))
        assertEquals("main.lua", withScript.scriptFile)
    }

    @Test
    fun matchesByGameCodeAndOptionalCrc() {
        val manifest = PackManifest.parse(validJson)
        assertTrue(manifest.matches("BPRE", 0x1A2B3C4DL))
        assertFalse(manifest.matches("BPRE", 0x99999999L))
        assertFalse(manifest.matches("AAAA", 0x1A2B3C4DL))
    }

    @Test
    fun emptyCrc32ListMatchesAnyCrc() {
        val json = validJson.replace("""["0x1A2B3C4D"]""", "[]")
        val manifest = PackManifest.parse(json)
        assertTrue(manifest.matches("BPRE", 0L))
        assertTrue(manifest.matches("BPRE", 0x7777L))
    }

    @Test(expected = PackManifest.InvalidManifestException::class)
    fun rejectsUnsupportedFormatVersion() {
        PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 99"""))
    }

    @Test
    fun validIds() {
        assertTrue(PackManifest.isValidId("demo-pipeline"))
        assertTrue(PackManifest.isValidId("a"))
        assertTrue(PackManifest.isValidId("pack-123"))
    }

    @Test
    fun invalidIds() {
        assertFalse(PackManifest.isValidId(""))
        assertFalse(PackManifest.isValidId("../saves"))
        assertFalse(PackManifest.isValidId("a/b"))
        assertFalse(PackManifest.isValidId("Has Spaces"))
        assertFalse(PackManifest.isValidId("UPPER"))
        assertFalse(PackManifest.isValidId("a".repeat(65)))
    }

    @Test
    fun formatVersion2AcceptsStyles() {
        val v2 = validJson.replace(""""formatVersion": 1""", """"formatVersion": 2, "styles": ["style.css", "theme/dark.css"]""")
        val manifest = PackManifest.parse(v2)
        assertEquals(2, manifest.formatVersion)
        assertEquals(listOf("style.css", "theme/dark.css"), manifest.styleFiles)
        assertEquals(emptyList<String>(), PackManifest.parse(validJson).styleFiles)
    }

    @Test
    fun formatVersion4AcceptsGameScript() {
        val v4 = validJson.replace(""""formatVersion": 1""", """"formatVersion": 4, "gameScript": "game.lua"""")
        assertEquals("game.lua", PackManifest.parse(v4).gameScriptFile)
        assertNull(PackManifest.parse(validJson).gameScriptFile)
        assertNull(PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 4""")).gameScriptFile)
    }

    @Test(expected = PackManifest.InvalidManifestException::class)
    fun gameScriptNeedsFormatVersion4() {
        PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 3, "gameScript": "game.lua""""))
    }

    @Test(expected = PackManifest.InvalidManifestException::class)
    fun stylesNeedFormatVersion2() {
        PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 1, "styles": ["style.css"]"""))
    }

    @Test
    fun formatVersion3AcceptsMemoryWritePermission() {
        val v3 = validJson.replace(""""formatVersion": 1""", """"formatVersion": 3, "permissions": ["memory-write"]""")
        val manifest = PackManifest.parse(v3)
        assertEquals(setOf("memory-write"), manifest.permissions)
        assertTrue(manifest.canWriteMemory)
    }

    @Test
    fun noPermissionsMeansReadOnly() {
        val manifest = PackManifest.parse(validJson)
        assertEquals(emptySet<String>(), manifest.permissions)
        assertFalse(manifest.canWriteMemory)
        // Older packs keep working unchanged under format 3 too.
        assertFalse(PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 3""")).canWriteMemory)
    }

    @Test(expected = PackManifest.InvalidManifestException::class)
    fun permissionsNeedFormatVersion3() {
        PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 2, "permissions": ["memory-write"]"""))
    }

    @Test(expected = PackManifest.InvalidManifestException::class)
    fun unknownPermissionIsRefused() {
        PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 3, "permissions": ["memory-writes"]"""))
    }

    @Test
    fun emptyPermissionsListIsFine() {
        val manifest = PackManifest.parse(validJson.replace(""""formatVersion": 1""", """"formatVersion": 3, "permissions": []"""))
        assertFalse(manifest.canWriteMemory)
    }

    // ---- match.variants (formatVersion 5) ------------------------------------------------

    private fun variantPack(variants: String, topLevel: String = "") = PackManifest.parse(
        """
        {
          "id": "multi", "name": "Multi", "version": "1.0.0", "formatVersion": 5,
          "match": { $topLevel "variants": $variants },
          "layout": "layout.json"
        }
        """.trimIndent(),
    )

    private val threeBuilds = """
        [
          { "id": "us-hack", "gameCode": "AXYE", "crc32": ["0xCAFEBABE"] },
          { "id": "us10", "gameCode": "AXYE", "version": 0 },
          { "id": "us11", "gameCode": "AXYE", "version": [1, 2] },
          { "id": "eu", "gameCode": ["AXYD", "AXYF"] }
        ]
    """.trimIndent()

    @Test
    fun variantsParseInOrder() {
        val m = variantPack(threeBuilds)
        assertEquals(listOf("us-hack", "us10", "us11", "eu"), m.variants.map { it.id })
        assertEquals(PackVariant("us11", listOf("AXYE"), listOf(1, 2)), m.variants[2])
        assertEquals(listOf("AXYD", "AXYF"), m.variants[3].gameCodes)
        assertEquals(listOf(0xCAFEBABEL), m.variants[0].crc32s)
        assertEquals(listOf("AXYE", "AXYD", "AXYF"), m.allGameCodes)
    }

    @Test
    fun variantsMatchByCodeAndCrcNotVersion() {
        val m = variantPack(threeBuilds)
        assertTrue(m.matches("AXYE", 0x1234))
        assertTrue(m.matches("AXYF", 0x1234))
        assertFalse(m.matches("AXYJ", 0x1234))
    }

    @Test
    fun variantForPicksTheFirstThatFits() {
        val m = variantPack(threeBuilds)
        assertEquals("us-hack", m.variantFor("AXYE", 0, 0xCAFEBABE)?.id) // listed first, wins over us10
        assertEquals("us10", m.variantFor("AXYE", 0, 0x1234)?.id)
        assertEquals("us11", m.variantFor("AXYE", 2, 0x1234)?.id)
        assertNull(m.variantFor("AXYE", 3, 0x1234)) // a revision nobody mapped
        assertEquals("eu", m.variantFor("AXYD", 7, 0x1234)?.id) // no version = any
        assertNull(m.variantFor("AXYJ", 0, 0x1234))
    }

    @Test
    fun topLevelGameCodeStillWorksBesideVariants() {
        val m = variantPack("""[{ "id": "eu", "gameCode": "AXYD" }]""", topLevel = """"gameCode": ["AXYE"],""")
        assertTrue(m.matches("AXYE", 1))
        assertTrue(m.matches("AXYD", 1))
        assertNull(m.variantFor("AXYE", 0, 1))
        assertEquals(listOf("AXYE", "AXYD"), m.allGameCodes)
    }

    @Test
    fun otherRegionSkipsCodesTheVariantsCover() {
        val m = variantPack(threeBuilds)
        assertFalse(m.matchesOtherRegion("AXYD"))
        assertTrue(m.matchesOtherRegion("AXYJ"))
        assertFalse(m.matchesOtherRegion("BXYJ"))
    }

    @Test
    fun crcPinnedVariantsAreNeverOfferedToOtherRegions() {
        val m = variantPack("""[{ "id": "hack", "gameCode": "AXYE", "crc32": ["0x1"] }]""")
        assertFalse(m.matchesOtherRegion("AXYJ"))
    }

    @Test
    fun manifestsWithoutVariantsBehaveAsBefore() {
        val m = PackManifest.parse(validJson)
        assertTrue(m.variants.isEmpty())
        assertEquals(m.gameCodes, m.allGameCodes)
        assertNull(m.variantFor("BPRE", 0, 0x1A2B3C4D))
    }

    @Test(expected = PackManifest.InvalidManifestException::class)
    fun variantsNeedFormatVersion5() {
        PackManifest.parse(validJson.replace(""""match": {""", """"match": { "variants": [{ "id": "a", "gameCode": "BPRE" }],"""))
    }

    @Test
    fun badVariantsAreRefused() {
        val bad = listOf(
            """[{ "gameCode": "AXYE" }]""", // no id
            """[{ "id": "US 1.0", "gameCode": "AXYE" }]""", // id not [a-z0-9-]
            """[{ "id": "a", "gameCode": "AXYE" }, { "id": "a", "gameCode": "AXYD" }]""", // id twice
            """[{ "id": "a" }]""", // no gameCode
            """[{ "id": "a", "gameCode": "AXYE", "version": "one" }]""",
            """[{ "id": "a", "gameCode": "AXYE", "version": 300 }]""",
            """[{ "id": "a", "gameCode": "AXYE", "crc32": ["zz"] }]""",
            """["AXYE"]""", // not an object
        )
        for (variants in bad) {
            val refused = runCatching { variantPack(variants) }.exceptionOrNull()
            assertTrue("should refuse $variants", refused is PackManifest.InvalidManifestException)
        }
    }
}
