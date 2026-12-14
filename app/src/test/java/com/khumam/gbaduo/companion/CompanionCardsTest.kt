package com.khumam.gbaduo.companion

import org.junit.Assert.assertEquals
import org.junit.Test

class CompanionCardsTest {

    private fun installed(id: String, version: String = "1.0.0") = PackManifest.parse(
        """{"id":"$id","name":"$id","version":"$version","author":"a","formatVersion":1,
            "match":{"gameCode":["BPRE"],"crc32":[]},"tickHz":4,"layout":"layout.json","values":{}}""",
    )

    private fun web(id: String, version: String = "1.0.0", minApp: String? = null, overview: String? = null, description: String = "") = CatalogPack(
        id = id, title = id, description = description, version = version, author = "a", official = true,
        download = "https://x/$id.zip", sha256 = null, games = listOf(CatalogGame("G", "BPRE")),
        minAppVersion = minApp, canModifyGame = false, overview = overview,
    )

    private fun build(
        installed: List<PackManifest> = emptyList(),
        web: List<CatalogPack> = emptyList(),
        assigned: String? = null,
    ) = CompanionCards.build(installed, web, assigned, appVersion = "0.1.15")

    @Test fun `with a pack to choose, no pack comes first and is in use while none is assigned`() {
        assertEquals(CompanionCard.NoPack(inUse = true), build(installed = listOf(installed("a"))).first())
        assertEquals(CompanionCard.NoPack(inUse = true), build(web = listOf(web("w"))).first())
    }

    @Test fun `an assigned pack the list does not show can still be taken off`() {
        assertEquals(listOf(CompanionCard.NoPack(inUse = false), CompanionCard.Import), build(assigned = "gone"))
    }

    @Test fun `no web packs gives installed then import with only the assigned one marked`() {
        val cards = build(installed = listOf(installed("a"), installed("b")), assigned = "b")
        assertEquals(
            listOf(
                CompanionCard.NoPack(inUse = false),
                CompanionCard.Installed(installed("a"), assigned = false),
                CompanionCard.Installed(installed("b"), assigned = true),
                CompanionCard.Import,
            ),
            cards,
        )
    }

    @Test fun `a new web pack sits between installed and import`() {
        val cards = build(installed = listOf(installed("a")), web = listOf(web("w")))
        assertEquals(
            listOf(CompanionCard.NoPack(true), CompanionCard.Installed(installed("a"), false), CompanionCard.Web(web("w"), update = false), CompanionCard.Import),
            cards,
        )
    }

    @Test fun `a web pack already installed at the same version is not duplicated`() {
        val cards = build(installed = listOf(installed("a")), web = listOf(web("a")))
        assertEquals(listOf(CompanionCard.NoPack(true), CompanionCard.Installed(installed("a"), false), CompanionCard.Import), cards)
    }

    @Test fun `a newer web version replaces the installed card with an update card`() {
        val cards = build(installed = listOf(installed("a", "1.0.0")), web = listOf(web("a", "1.1.0")))
        assertEquals(listOf(CompanionCard.NoPack(true), CompanionCard.Web(web("a", "1.1.0"), update = true), CompanionCard.Import), cards)
    }

    @Test fun `a web pack that needs a newer app is left out`() {
        val cards = build(web = listOf(web("w", minApp = "9.0.0")))
        assertEquals(listOf(CompanionCard.Import), cards)
    }

    @Test fun `nothing installed and nothing on the web gives only import`() {
        assertEquals(listOf(CompanionCard.Import), build())
    }

    @Test fun `an installed card takes the overview image from the catalog entry with its id`() {
        val cards = build(installed = listOf(installed("a")), web = listOf(web("a", overview = "https://x/a.png")))
        assertEquals("https://x/a.png", cards.filterIsInstance<CompanionCard.Installed>().single().overview)
    }

    @Test fun `a web card carries its overview image`() {
        val cards = build(web = listOf(web("w", overview = "https://x/w.png")))
        assertEquals("https://x/w.png", cards.filterIsInstance<CompanionCard.Web>().single().overview)
    }

    @Test fun `an installed card takes the description from the catalog entry with its id`() {
        val cards = build(installed = listOf(installed("a")), web = listOf(web("a", description = "Tracks your party.")))
        assertEquals("Tracks your party.", cards.filterIsInstance<CompanionCard.Installed>().single().description)
    }

    @Test fun `an installed card has no description when the catalog does not know the pack`() {
        val cards = build(installed = listOf(installed("a")))
        assertEquals(null, cards.filterIsInstance<CompanionCard.Installed>().single().description)
    }

    @Test fun `import is always last and there is no reload card`() {
        val cards = build(installed = listOf(installed("a")), web = listOf(web("w")))
        assertEquals(CompanionCard.Import, cards.last())
        assertEquals(1, cards.count { it === CompanionCard.Import })
        assertEquals(3, cards.size - 1)
    }

    @Test fun `an installed pack's own overview picture wins over the catalog's`() {
        val cards = CompanionCards.build(
            installed = listOf(installed("a")), web = listOf(web("a", overview = "https://x/a.png")),
            assignedId = null, appVersion = "0.1.15", localOverview = { "file:/packs/a/overview/a.png" },
        )
        assertEquals("file:/packs/a/overview/a.png", cards.filterIsInstance<CompanionCard.Installed>().single().overview)
    }

    @Test fun `an imported pack with an overview folder has a picture even without the catalog`() {
        val cards = CompanionCards.build(
            installed = listOf(installed("a")), web = emptyList(),
            assignedId = null, appVersion = "0.1.15", localOverview = { "file:/packs/a/overview/a.png" },
        )
        assertEquals("file:/packs/a/overview/a.png", cards.filterIsInstance<CompanionCard.Installed>().single().overview)
    }

    @Test fun `a pack with no overview folder falls back to the catalog's picture`() {
        val cards = CompanionCards.build(
            installed = listOf(installed("a")), web = listOf(web("a", overview = "https://x/a.png")),
            assignedId = null, appVersion = "0.1.15", localOverview = { null },
        )
        assertEquals("https://x/a.png", cards.filterIsInstance<CompanionCard.Installed>().single().overview)
    }

    @Test fun `other region packs follow exact ones and are marked`() {
        val exact = installed("a")
        val other = installed("b")
        val cards = CompanionCards.build(listOf(exact), listOf(web("w")), null, "0.1.15", installedOtherRegion = listOf(other), webOtherRegion = listOf(web("x")))
        assertEquals(
            listOf(
                CompanionCard.NoPack(true),
                CompanionCard.Installed(exact, false),
                CompanionCard.Installed(other, false, otherRegion = true),
                CompanionCard.Web(web("w"), update = false),
                CompanionCard.Web(web("x"), update = false, otherRegion = true),
                CompanionCard.Import,
            ),
            cards,
        )
    }

    @Test fun `a pack matching the exact code is never marked other region`() {
        val a = installed("a")
        val cards = CompanionCards.build(listOf(a), emptyList(), null, "0.1.15", installedOtherRegion = listOf(a))
        assertEquals(listOf(CompanionCard.NoPack(true), CompanionCard.Installed(a, false), CompanionCard.Import), cards)
    }

    @Test fun `same game family ignores region letter and GB codes`() {
        assert(PackManifest.sameGame("BPRE", "BPRJ"))
        assert(!PackManifest.sameGame("BPRE", "BPGE"))
        assert(!PackManifest.sameGame("DMG-", "DMG-"))
    }

    @Test fun `a pack with crcs is not offered to another region`() {
        val pinned = PackManifest.parse(
            """{"id":"p","name":"p","version":"1.0.0","author":"a","formatVersion":1,
                "match":{"gameCode":["BPRE"],"crc32":["0x1234"]},"tickHz":4,"layout":"layout.json","values":{}}""",
        )
        assert(!pinned.matchesOtherRegion("BPRJ"))
        assert(installed("a").matchesOtherRegion("BPRJ"))
        assert(!installed("a").matchesOtherRegion("BPRE"))
    }
}
