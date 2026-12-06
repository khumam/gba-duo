package com.khumam.gbaduo.cheats

import com.khumam.gbaduo.library.Platform
import com.khumam.gbaduo.library.artwork.Http
import com.khumam.gbaduo.library.artwork.HttpResponse
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.IOException
import java.io.File

class CheatSupportTest {
    @get:Rule val temp = TemporaryFolder()

    @Test fun groupsGbaAddressAndValueAcrossLibretroSeparators() {
        val result = CheatFile.parse("""
            cheats = "8035"
            cheat10_desc = "Multiple words"
            cheat10_code = "02000000+0001+02000004+0002"
            cheat2_code = "02000008+00000003"
            cheat2_desc = "Long value"
            cheat4_code = ""
            cheat9_desc = "RetroArch-only memory cheat"
            cheat9_code = "02000008:FF"
            cheat9_handler = "1"
        """.trimIndent(), Platform.GBA)
        assertEquals(1, result.unsupported)
        assertEquals(listOf(2, 10), result.codes.map(CheatCode::index))
        assertEquals(listOf("02000008 00000003"), result.codes[0].lines)
        assertEquals(listOf("02000000 0001", "02000004 0002"), result.codes[1].lines)
    }

    @Test fun preservesGameBoyCodeBoundariesAndSkipsIncompleteCodes() {
        val result = CheatFile.parse("""
            cheats = 3
            cheat0_code = "0101A0C0+ABC+123+456"
            cheat0_desc = "Two lines"
            cheat0_enable = true
            cheat1_code = "C001:02"
            cheat2_code = "0101A0C0+NOTACODE"
        """.trimIndent(), Platform.GBC)
        assertEquals(1, result.unsupported)
        assertEquals(listOf("0101A0C0", "ABC-123-456"), result.codes[0].lines)
        assertEquals(listOf("010201C0"), result.codes[1].lines)
    }

    @Test fun fetchesOneIndexAndOneSelectedFileAndReusesBothOffline() {
        var clock = System.currentTimeMillis()
        var offline = false
        val calls = mutableListOf<String>()
        val http = object : Http {
            override fun get(url: String, headers: Map<String, String>): HttpResponse {
                calls += url
                if (offline) throw IOException("offline")
                return HttpResponse(200, (if (url.endsWith("index.json")) INDEX else CHT).toByteArray())
            }
        }
        val cache = temp.newFolder()
        val catalog = CheatCatalog(http, cache) { clock }
        val entry = catalog.index(Platform.GBA).single()
        assertTrue(entry.matches(CheatCatalog.crcTag(0x64af321)))
        assertEquals("Test (USA) · CodeBreaker", entry.displayName)
        assertEquals(1, calls.size)
        val codes = catalog.codes(Platform.GBA, entry.file)
        assertEquals(listOf("02000000 0001"), codes.codes.single().lines)
        assertEquals(listOf("gba/index.json", "gba/Test%20%28USA%29%20%2B.cht"), calls.map { it.substringAfter("/main/") })
        clock += 1000
        assertEquals(entry, catalog.index(Platform.GBA).single())
        assertEquals(codes, catalog.codes(Platform.GBA, entry.file))
        assertEquals(2, calls.size)
        offline = true
        clock += 25 * 60 * 60 * 1000L
        assertEquals(entry, catalog.index(Platform.GBA).single())
        assertEquals(codes, catalog.codes(Platform.GBA, entry.file))
    }

    @Test fun selectedCodesStayLocalAndKeepTheirSourceOrder() {
        val dir = temp.newFolder()
        val store = GameCheats(dir)
        val first = CheatCode(0, "First", listOf("02000000 0001"))
        val second = CheatCode(5, "Second", listOf("02000004 0002"))
        assertTrue(store.active().isEmpty())
        store.openList("Test.cht", "Test")
        store.select("Test.cht", listOf(second, first))
        val reloaded = GameCheats(dir)
        assertEquals(listOf("02000000 0001", "02000004 0002"), reloaded.groups().getValue("Test.cht"))
        reloaded.openList("Test.cht", "Test")
        reloaded.select("Test.cht", listOf(second))
        assertEquals(listOf("02000004 0002"), reloaded.groups().getValue("Test.cht"))
        reloaded.openList("Other.cht", "Other")
        assertEquals(CheatListLink("Other.cht", "Other"), reloaded.selection().list)
        assertTrue(reloaded.groups().isEmpty())
    }

    @Test fun migratesTheNewestListAndIgnoresCodesFromOtherLists() {
        val dir = temp.newFolder()
        File(dir, "cheats.json").writeText("""
            {"version":1,"lists":[{"file":"New.cht","title":"New list"},{"file":"Old.cht","title":"Old list"}],"active":[
              {"source":"Old.cht","index":0,"name":"Old","lines":["02000000 0001"]},
              {"source":"New.cht","index":0,"name":"New","lines":["02000004 0002"]}
            ]}
        """.trimIndent())
        val store = GameCheats(dir)
        assertEquals(CheatListLink("New.cht", "New list"), store.selection().list)
        assertEquals(mapOf("New.cht" to listOf("02000004 0002")), store.groups())
        store.select("New.cht", emptyList())
        assertTrue(GameCheats(dir).active().isEmpty())
        assertEquals(CheatListLink("New.cht", "New list"), GameCheats(dir).selection().list)
    }

    private companion object {
        const val INDEX = """{"schemaVersion":1,"platform":"gba","entries":[{"file":"Test (USA) +.cht","title":"Test","romName":"Test (USA)","crc32s":["064af321"],"format":"CodeBreaker"}]}"""
        const val CHT = "cheats = 1\ncheat0_desc = \"Test\"\ncheat0_code = \"02000000+0001\"\n"
    }
}
