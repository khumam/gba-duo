package com.khumam.gbaduo.settings

import android.content.Intent
import android.os.Looper
import android.text.method.PasswordTransformationMethod
import android.view.View
import android.view.ViewGroup
import android.widget.EditText
import android.widget.TextView
import androidx.core.view.children
import com.khumam.gbaduo.R
import com.khumam.gbaduo.achievements.HardcoreMode
import com.khumam.gbaduo.cheats.CheatCode
import com.khumam.gbaduo.cheats.GameCheats
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class RetroAchievementsActivityTest {
    @get:Rule val temp = TemporaryFolder()

    private fun fields(view: View): List<EditText> = when (view) {
        is EditText -> listOf(view)
        is ViewGroup -> (0 until view.childCount).flatMap { fields(view.getChildAt(it)) }
        else -> emptyList()
    }

    @Test
    fun passwordIsMasked() {
        val activity = Robolectric.buildActivity(RetroAchievementsActivity::class.java).setup().get()
        val (username, password) = fields(activity.window.decorView)
        password.setText("secret")
        // Shown as dots, not the text: setSingleLine() must not have replaced the password transformation.
        assertTrue(password.transformationMethod is PasswordTransformationMethod)
        val shown = password.transformationMethod.getTransformation(password.text, password).toString()
        assertEquals("••••••", shown)
        assertTrue(username.transformationMethod !is PasswordTransformationMethod)
    }

    @Test
    fun togglingHardcoreFromSettingsLocksTheCheatsCard() {
        val app = RuntimeEnvironment.getApplication()
        val gameDir = temp.newFolder()
        val source = "Example.cht"
        val code = CheatCode(0, "Example", listOf("02000000 0001"))
        val beforeHardcore = HardcoreMode.cheatAccess(app)
        GameCheats(gameDir, beforeHardcore.generation).apply {
            openList(source, "Example")
            select(source, listOf(code))
            assertEquals(mapOf(source to code.lines), groups())
        }
        val intent = Intent(app, GameSettingsActivity::class.java)
            .putExtra(GameSettingsActivity.EXTRA_GAME_DIR, gameDir.absolutePath)
        Robolectric.buildActivity(GameSettingsActivity::class.java, intent).use { gameSettings ->
            val game = gameSettings.setup().get()
            val cheats = card(game.window.decorView, game.getString(R.string.cheats_title))
            assertTrue(cheats.isEnabled)
            Robolectric.buildActivity(RetroAchievementsActivity::class.java).use { settings ->
                val retro = settings.setup().get()
                val hardcore = card(retro.window.decorView, retro.getString(R.string.hardcore_title))
                assertTrue(hardcore.performClick())
                shadowOf(Looper.getMainLooper()).idle()
                assertTrue(HardcoreMode.enabled(retro))
                val hardcoreAccess = HardcoreMode.cheatAccess(retro)
                assertTrue(hardcoreAccess.blocked)
                assertTrue(hardcoreAccess.generation != beforeHardcore.generation)
                assertTrue(GameCheats(gameDir, hardcoreAccess.generation).groups().isEmpty())
                assertFalse(cheats.isEnabled)
                assertFalse(cheats.isFocusable)
                assertTrue(cheats.views().filterIsInstance<TextView>().any { it.text == game.getString(R.string.cheats_hardcore) })
                cheats.performClick()
                assertNull(shadowOf(game).nextStartedActivity)

                assertTrue(hardcore.performClick())
                shadowOf(Looper.getMainLooper()).idle()
                assertFalse(HardcoreMode.enabled(retro))
                val casualAccess = HardcoreMode.cheatAccess(retro)
                assertEquals(hardcoreAccess.generation, casualAccess.generation)
                val restored = GameCheats(gameDir, casualAccess.generation)
                assertEquals(source, restored.selection().list?.file)
                assertTrue(restored.groups().isEmpty())
                restored.select(source, listOf(code))
                assertEquals(mapOf(source to code.lines), restored.groups())
                assertTrue(cheats.isEnabled)
                assertTrue(cheats.performClick())
                assertEquals(CheatsActivity::class.java.name, shadowOf(game).nextStartedActivity.component?.className)
            }
        }
    }

    private fun card(root: View, title: String): View {
        val text = root.views().filterIsInstance<TextView>().single { it.text.toString() == title.uppercase() }
        return generateSequence(text as View) { it.parent as? View }.first { it.isClickable }
    }

    private fun View.views(): Sequence<View> = sequence {
        yield(this@views)
        if (this@views is ViewGroup) for (child in this@views.children) yieldAll(child.views())
    }
}
