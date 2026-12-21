package com.khumam.gbaduo.companion

import android.graphics.Bitmap
import androidx.compose.ui.graphics.asImageBitmap
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.MessageDigest
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.junit4.createComposeRule
import com.khumam.gbaduo.companion.android.AndroidCompanionPlatform
import com.khumam.gbaduo.companion.style.CssParser
import com.khumam.gbaduo.companion.tree.CompanionTree
import com.khumam.gbaduo.companion.ui.CompanionScreen
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File
import androidx.compose.ui.graphics.Color as ComposeColor

/** Replay a Linux mGBA snapshot, not a second emulator. No live input or network. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "w538dp-h468dp-land-mdpi")
class PackAuditTest {
    @get:Rule val compose = createComposeRule()

    private data class Page(val tree: CompanionTree, val platform: AndroidCompanionPlatform, val screen: PackScreen)
    @Test fun replay() {
        val out = File(System.getenv("GBADUO_AUDIT_REPLAY") ?: "../linux/build/debian-arm64/replay")
        val repo = File("../../gbaduo-companions")
        val builtIn = CssParser.parse(File("src/main/assets/${PackStyles.BUILT_IN_ASSET}").readText())
        val current = mutableStateOf<Page?>(null)
        lateinit var view: android.view.View
        compose.setContent {
            view = androidx.compose.ui.platform.LocalView.current
            Box(Modifier.fillMaxSize().background(ComposeColor.Black)) {
                current.value?.let { p -> key(p.tree) { CompanionScreen(p.tree, p.platform, screen = p.screen) } }
            }
        }
        File(out,"android-manifests.tsv").printWriter().use { log ->
            for(dir in repo.listFiles().orEmpty().sortedBy { it.name }) {
                val source = File(dir,"manifest.json")
                if (!source.isFile) continue
                try {
                    val m = PackManifest.parse(source.readText())
                    val layout = LayoutParser.parseWithWarnings(File(dir,m.layoutFile).readText())
                    val styles = PackStyles.forPack(m,dir)
                    log.println(listOf(dir.name,m.id,"OK",layout.warnings.size,styles.sumOf { it.warnings.size }).joinToString("\t"))
                }catch(e:Exception){ log.println(dir.name+"\tERROR\t"+e.message) }
            }
        }
        var done = 0
        val matrices = listOf(out, File(out.parentFile, "layouts")).filter { File(it, "matrix.tsv").isFile }
        for (folder in matrices) for (row in File(folder,"matrix.tsv").readLines().drop(1)) {
            val fields = row.split('\t')
            val dest = File(folder,fields.first())
            val image = File(dest,"android.png")
            check(File(dest,"pass").exists() && File(dest,"snapshot.json").exists()) { "Missing capture in $dest" }
            File(out,"active.txt").writeText(fields.first())
            val root = File(repo, fields[2])
            val manifest = PackManifest.parse(File(root,"manifest.json").readText())
            val styles = PackStyles.forPack(manifest,root)
            val layout = LayoutParser.parseWithWarnings(File(root,manifest.layoutFile).readText())
            val platform = AndroidCompanionPlatform(root,(listOf(builtIn)+styles).flatMap { it.fontFaces })
            val missing = mutableSetOf<String>()
            val tree = CompanionTree(layout.root,listOf(builtIn),styles, { name ->
                if (!name.startsWith("gfx:")) platform.loadImage(name) else {
                    val hash = MessageDigest.getInstance("SHA-256").digest(name.toByteArray()).joinToString("") { "%02x".format(it) }
                    val f = File(dest,hash)
                    if(!f.isFile){ missing.add(name); null }else {
                        val data = ByteBuffer.wrap(f.readBytes()).order(ByteOrder.LITTLE_ENDIAN).asIntBuffer()
                        val w = data.get()
                        val h = data.get()
                        val pixels = IntArray(w*h)
                        data.get(pixels)
                        Bitmap.createBitmap(pixels,w,h,Bitmap.Config.ARGB_8888).asImageBitmap()
                    }
                }
            })
            val values = JsonTree.parseObject(File(dest,"snapshot.json").readText())
            val ui = JsonTree.parseObject(File(dest,"ui.json").readText())
            tree.update(values - "ui")
            tree.perform(listOf(Action.Set(ui)))
            compose.runOnIdle { current.value = Page(tree,platform,manifest.screen) }
            compose.waitForIdle()
            compose.runOnUiThread {
                check(view.width==538 && view.height==468) { "${view.width}x${view.height}" }
                val bmp = Bitmap.createBitmap(538,468,Bitmap.Config.ARGB_8888)
                view.draw(android.graphics.Canvas(bmp))
                image.outputStream().use { bmp.compress(Bitmap.CompressFormat.PNG,100,it) }
                bmp.recycle()
            }
            File(dest,"missing.txt").writeText(missing.size.toString())
            File(dest,"warnings.txt").writeText((layout.warnings + styles.flatMap { it.warnings } + tree.warnings).joinToString("\n"))
            done++
        }
        println("Rendered $done cases")
    }
}
