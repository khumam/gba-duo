package com.khumam.gbaduo.achievements

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class AchievementListTest {
    @get:Rule val temp = TemporaryFolder()

    /** As achievements.c sends it: title, description, points, unlocked bits, progress, id. */
    private val fields = arrayOf(
        "First Steps", "Beat the first gym", "5", "1", "", "1001",
        "Collector", "Catch 50", "10", "0", "3/50", "1002",
    )

    /** RetroAchievements sends its warnings as achievements, all with this id. */
    private fun warning(title: String, description: String) = arrayOf(title, description, "0", "1", "", "101000001")

    private val emulator = warning("Warning: Unknown Emulator", "Hardcore unlocks cannot be earned using this emulator.")
    private val version = warning("Unsupported Game Version", "This version of the game has not been tested.")

    @Test fun readsTheNativeFieldsAndAddsUpWhatIsUnlocked() {
        val list = AchievementList.fromNative("ash", fields)!!

        assertEquals(listOf("First Steps", "Collector"), list.items.map { it.title })
        assertEquals(Achievement("Collector", "Catch 50", 10, unlocked = false, progress = "3/50"), list.items[1])
        assertEquals(1, list.unlocked)
        assertEquals(5, list.earnedPoints)
        assertEquals(15, list.points)
    }

    @Test fun warningsAreNotAchievements() {
        val list = AchievementList.fromNative("ash", emulator + fields)!!

        assertEquals(
            listOf(
                Achievement("First Steps", "Beat the first gym", 5, unlocked = true, progress = ""),
                Achievement("Collector", "Catch 50", 10, unlocked = false, progress = "3/50"),
            ),
            list.items,
        )
        assertEquals(1, list.unlocked)
        assertNull("the emulator warning is not about this game", list.notice)
    }

    @Test fun anUnsupportedRomKeepsWhyInsteadOfAList() {
        val file = File(temp.root, AchievementList.FILE_NAME)
        val list = AchievementList.fromNative("ash", emulator + version)!!

        assertEquals(emptyList<Achievement>(), list.items)
        assertEquals(AchievementList.Notice("Unsupported Game Version", "This version of the game has not been tested."), list.notice)
        list.save(file)
        assertEquals(list, AchievementList.load(file, "ash"))
    }

    @Test fun aSetWithOnlyTheEmulatorWarningIsAGameWithNoAchievements() {
        val list = AchievementList.fromNative("ash", emulator)!!

        assertEquals(emptyList<Achievement>(), list.items)
        assertNull(list.notice)
    }

    @Test fun aListSavedWithWarningsMixedInIsForgotten() {
        val file = File(temp.root, AchievementList.FILE_NAME)
        file.writeText(
            """{"user":"ash","achievements":[{"title":"Warning: Unknown Emulator","description":"","points":0,"unlocked":true,"progress":""}]}""",
        )

        assertNull(AchievementList.load(file, "ash"))
    }

    @Test fun noGameOrAnEmptySetIsNoList() {
        assertNull(AchievementList.fromNative("ash", null))
        assertNull(AchievementList.fromNative("ash", emptyArray()))
    }

    @Test fun whatIsSavedIsReadBackForTheSamePlayer() {
        val file = File(temp.root, AchievementList.FILE_NAME)
        val list = AchievementList.fromNative("ash", fields)!!

        list.save(file)

        assertEquals(list, AchievementList.load(file, "ash"))
        assertEquals("RetroAchievements names ignore case", list.items, AchievementList.load(file, "Ash")?.items)
    }

    @Test fun anotherPlayersListABrokenFileOrNoneShowsNothing() {
        val file = File(temp.root, AchievementList.FILE_NAME)
        assertNull(AchievementList.load(file, "ash"))
        AchievementList.fromNative("ash", fields)!!.save(file)

        assertNull(AchievementList.load(file, "gary"))
        assertNull(AchievementList.load(file, null))
        file.writeText("{not json")
        assertNull(AchievementList.load(file, "ash"))
    }
}
