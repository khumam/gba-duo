package com.khumam.gbaduo.companion

import android.graphics.Bitmap
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.junit4.createComposeRule
import com.khumam.gbaduo.companion.android.AndroidCompanionPlatform
import com.khumam.gbaduo.companion.style.CssParser
import com.khumam.gbaduo.companion.tree.CompanionTree
import com.khumam.gbaduo.companion.ui.CompanionScreen
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File
import androidx.compose.ui.graphics.Color as ComposeColor

/** Generate the Android reference used by linux/tests/compare_packs.py. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
// The Thor's bottom screen is 1080x1240; half size keeps the reference images small.
@Config(sdk = [34], qualifiers = "w360dp-h413dp-hdpi")
class WidgetReferenceTest {

    @get:Rule
    val compose = createComposeRule()

    private fun renderPack(name: String): Bitmap {
        val packDir = File("../linux/tests", name)
        val manifest = PackManifest.parse(File(packDir, "manifest.json").readText())
        val builtIn = CssParser.parse(File("src/main/assets/${PackStyles.BUILT_IN_ASSET}").readText())
        val styles = PackStyles.forPack(manifest, packDir)
        styles.forEach { assertTrue("$name CSS warnings: ${it.warnings}", it.warnings.isEmpty()) }
        val layout = LayoutParser.parseWithWarnings(File(packDir, manifest.layoutFile).readText())
        assertTrue("$name layout warnings: ${layout.warnings}", layout.warnings.isEmpty())

        val platform = AndroidCompanionPlatform(packDir, (listOf(builtIn) + styles).flatMap { it.fontFaces })
        val tree = CompanionTree(layout.root, listOf(builtIn), styles, platform::loadImage)
        tree.update(emptyMap<String, Any>())
        lateinit var view: android.view.View
        compose.setContent {
            view = androidx.compose.ui.platform.LocalView.current
            // The companion screen's own background, as in CompanionPresentation.
            Box(Modifier.fillMaxSize().background(ComposeColor.Black)) { CompanionScreen(tree, platform) }
        }
        compose.waitForIdle()
        assertTrue("$name: style warnings ${tree.warnings}", tree.warnings.isEmpty())
        return compose.runOnUiThread {
            Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888).also {
                view.draw(android.graphics.Canvas(it))
            }
        }
    }

    @Test fun widgets() {
        val image = renderPack("widgets")
        File("../linux/build/ref-widgets.png").outputStream().use {
            image.compress(Bitmap.CompressFormat.PNG, 100, it)
        }
    }
}
