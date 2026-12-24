package com.khumam.gbaduo.library

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class GameMarksStoreTest {
    private val context get() = RuntimeEnvironment.getApplication()
    private fun game(folder: String): RomEntry {
        val tree = DocumentsContract.buildTreeDocumentUri("games", folder)
        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, "$folder/game.zip")
        return RomEntry(uri, "game.zip", "Game", "TEST")
    }

    @Before fun clearLibrary() {
        context.getSharedPreferences("library", Context.MODE_PRIVATE).edit().clear().commit()
    }

    @Test fun sameNameInTwoFoldersKeepsIndependentFavoritesAndPlayTimes() {
        val a = game("A")
        val b = game("B")
        val entries = listOf(a, b)
        GameMarksStore.setFavorite(context, a.libraryKey, true)
        GameMarksStore.recordPlayed(context, a.libraryKey, 10)
        val external = DocumentsContract.buildDocumentUri("games", "B/game.zip")
        GameMarksStore.recordPlayed(context, RomEntry.documentKey(external), 20)
        val marks = GameMarksStore.loadForShelf(context, entries)
        assertEquals(listOf(a), ShelfFilter.apply(entries, LibraryFilter.Favorites, emptySet(), marks))
        assertEquals(listOf(b, a), marks.recent(entries))
        assertNotEquals(a.libraryKey, RomEntry.documentKey(Uri.parse("content://other/document/A%2Fgame.zip")))
    }

    @Test fun legacyMarksMigrateOnceAndKeepMoreRecentExternalLaunchAndOfflineGames() {
        val a = game("A")
        val b = game("B")
        val entries = listOf(a, b)
        GameMarksStore.setFavorite(context, "game.zip", true)
        GameMarksStore.setFavorite(context, "offline.gba", true)
        GameMarksStore.recordPlayed(context, "game.zip", 10)
        GameMarksStore.recordPlayed(context, b.libraryKey, 20)
        val migrated = GameMarksStore.loadForShelf(context, entries)
        assertEquals(setOf(a.libraryKey, b.libraryKey, "offline.gba"), migrated.favorites)
        assertEquals(mapOf(a.libraryKey to 10L, b.libraryKey to 20L), migrated.played)
        GameMarksStore.setFavorite(context, a.libraryKey, false)
        val refreshed = GameMarksStore.loadForShelf(context, entries + game("C"))
        assertEquals(setOf(b.libraryKey, "offline.gba"), refreshed.favorites)
        assertEquals(migrated.played, refreshed.played)
    }

    @Test fun migrationRespectsRecentLimitAndKeepsNonDocumentUrisDistinct() {
        val entries = (0..GameMarks.MAX_RECENT).map { game("$it") }
        val migrated = GameMarks(played = mapOf("game.zip" to 10L)).migrate(entries)
        assertEquals(GameMarks.MAX_RECENT, migrated.recent(entries).size)
        val uri = Uri.parse("content://files/path/game.zip")
        assertEquals(uri.toString(), RomEntry.documentKey(uri))
    }
}
