package com.khumam.gbaduo.companion

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Color
import android.view.KeyEvent
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.test.junit4.createComposeRule
import com.khumam.gbaduo.companion.android.AndroidCompanionPlatform
import com.khumam.gbaduo.companion.style.CssParser
import com.khumam.gbaduo.companion.tree.CompanionTree
import com.khumam.gbaduo.companion.ui.CompanionScreen
import com.khumam.gbaduo.companion.ui.CompanionPad
import com.khumam.gbaduo.companion.ui.LocalCompanionPad
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File
import kotlin.math.abs
import androidx.compose.ui.graphics.Color as ComposeColor

/**
 * Renders the example packs in `docs-packs/examples` with their sample
 * snapshots through the real companion UI ([CompanionScreen]) and compares
 * them with the reference images in `src/test/screenshots`. Catches visual
 * regressions in the CSS renderer (colors, borders, gradients, text, layout).
 *
 * After an intended visual change, re-record with:
 *   ./gradlew :app:testDebugUnitTest --tests '*PackScreenshotTest' -PrecordScreenshots
 * On a mismatch the actual image and a diff (changed pixels in red) are written
 * to `build/screenshots/`.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
// The Thor's bottom screen is 1080x1240; half size keeps the reference images small.
@Config(sdk = [34], qualifiers = "w360dp-h413dp-hdpi")
class PackScreenshotTest {

    @get:Rule
    val compose = createComposeRule()

    private val examples = File("../docs-packs/examples")
    private val references = File("src/test/screenshots")
    private val output = File("build/screenshots")
    private val record = System.getProperty("gbaduo.recordScreenshots", "false") != "false"

    private fun renderPack(name: String, pad: CompanionPad? = null, checkHeader: Boolean = false, afterBuild: (CompanionTree) -> Unit = {}): Bitmap {
        val packDir = File(examples, name)
        val manifest = PackManifest.parse(File(packDir, "manifest.json").readText())
        val builtIn = CssParser.parse(File("src/main/assets/${PackStyles.BUILT_IN_ASSET}").readText())
        val styles = PackStyles.forPack(manifest, packDir)
        styles.forEach { assertTrue("$name CSS warnings: ${it.warnings}", it.warnings.isEmpty()) }
        val layout = LayoutParser.parseWithWarnings(File(packDir, manifest.layoutFile).readText())
        assertTrue("$name layout warnings: ${layout.warnings}", layout.warnings.isEmpty())

        val platform = AndroidCompanionPlatform(packDir, (listOf(builtIn) + styles).flatMap { it.fontFaces })
        val tree = CompanionTree(layout.root, listOf(builtIn), styles, platform::loadImage)
        tree.update(JsonTree.parseObject(File(packDir, "sample-snapshot.json").readText()))
        lateinit var view: android.view.View
        compose.setContent {
            view = LocalView.current
            // The companion screen's own background, as in CompanionPresentation.
            CompositionLocalProvider(LocalCompanionPad provides pad?.takeIf { it.active }) {
                Box(Modifier.fillMaxSize().background(ComposeColor.Black)) { CompanionScreen(tree, platform) }
            }
        }
        compose.waitForIdle()
        // The party-css header sits outside the pages widget. Switching pages must
        // leave its first 82 pixels (including the shadow at hdpi) unchanged.
        fun header(bitmap: Bitmap) = Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, 82)
        val before = if (checkHeader) header(capture(view)) else null
        compose.runOnUiThread { afterBuild(tree) }
        compose.waitForIdle()
        assertTrue("$name: style warnings ${tree.warnings}", tree.warnings.isEmpty())
        val result = capture(view)
        if (before != null) assertTrue("Header changed on navigation", before.sameAs(header(result)))
        return result
    }

    // Robolectric has no hardware frame commit callback. Draw the Compose root on its UI thread.
    private fun capture(view: android.view.View): Bitmap {
        return compose.runOnUiThread {
            Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888).also {
                view.draw(android.graphics.Canvas(it))
            }
        }
    }

    private fun verify(name: String, actual: Bitmap) {
        val reference = File(references, "$name.png")
        if (record) {
            reference.parentFile?.mkdirs()
            reference.outputStream().use { actual.compress(Bitmap.CompressFormat.PNG, 100, it) }
            return
        }
        if (!reference.isFile) fail("No reference image for '$name'; record one with -PrecordScreenshots")
        val expected = BitmapFactory.decodeFile(reference.path)
        if (expected.width != actual.width || expected.height != actual.height) {
            save(name, actual, null)
            fail("'$name' is ${actual.width}x${actual.height}, reference is ${expected.width}x${expected.height}")
        }
        val diff = Bitmap.createBitmap(actual.width, actual.height, Bitmap.Config.ARGB_8888)
        var changed = 0
        for (y in 0 until actual.height) {
            for (x in 0 until actual.width) {
                val a = actual.getPixel(x, y)
                val e = expected.getPixel(x, y)
                // Small per-channel differences are antialiasing noise between platforms.
                val differs = listOf(24, 16, 8, 0).any { shift -> abs((a ushr shift and 0xFF) - (e ushr shift and 0xFF)) > CHANNEL_TOLERANCE }
                if (differs) changed++
                diff.setPixel(x, y, if (differs) Color.RED else (e and 0x00FFFFFF) or 0x40000000)
            }
        }
        val allowed = actual.width * actual.height * PIXEL_TOLERANCE
        if (changed > allowed) {
            save(name, actual, diff)
            fail("'$name' differs from its reference in $changed pixels (allowed ${allowed.toInt()}); see ${output.absolutePath}")
        }
    }

    private fun save(name: String, actual: Bitmap, diff: Bitmap?) {
        output.mkdirs()
        File(output, "$name-actual.png").outputStream().use { actual.compress(Bitmap.CompressFormat.PNG, 100, it) }
        diff?.let { d -> File(output, "$name-diff.png").outputStream().use { d.compress(Bitmap.CompressFormat.PNG, 100, it) } }
    }

    @Test
    fun classicPackWithoutCss() = verify("classic", renderPack("classic"))

    @Test
    fun cssPackPartyTab() = verify("party-css-party", renderPack("party-css"))

    @Test
    fun cssPackBagTab() = verify(
        "party-css-bag",
        // .screen > pages > tabs > tab-bar > second tab ("Bag")
        renderPack("party-css") { tree -> tree.root.children[1].children[0].children[0].children[1].onClick!!.invoke() },
    )

    @Test
    fun controllerOpensBagAndClearsHighlightOnExit() {
        val pad = CompanionPad { false }.apply { enter() }
        val bitmap = renderPack("party-css", pad) {
            assertTrue(pad.key(KeyEvent.KEYCODE_DPAD_DOWN))
            assertTrue(pad.key(KeyEvent.KEYCODE_DPAD_RIGHT))
            assertTrue(pad.key(KeyEvent.KEYCODE_BUTTON_A))
            pad.leave()
        }
        verify("party-css-bag", bitmap)
    }

    @Test
    fun cssPackDetailPage() = verify(
        "party-css-detail",
        // .screen > pages > tabs > tab-content > party list > first member (after the list's `empty` part)
        renderPack("party-css", checkHeader = true) { tree -> tree.root.children[1].children[0].children[1].children[0].children[1].onClick!!.invoke() },
    )

    private companion object {
        const val CHANNEL_TOLERANCE = 40
        const val PIXEL_TOLERANCE = 0.002f
    }
}
