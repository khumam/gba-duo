package com.khumam.gbaduo.companion

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class PackScreenTest {

    @Test
    fun `the design screen and screens close to it keep the native layout`() {
        assertNull(PackScreen.DEFAULT.place(538f, 468f))
        assertNull(PackScreen.DEFAULT.place(537.5f, 468.3f)) // the Thor's bottom screen after dp rounding
    }

    @Test
    fun `a wider screen scales by height and centres`() {
        val p = PackScreen.DEFAULT.place(731f, 411f)!!
        assertEquals(538f, p.width)
        assertEquals(468f, p.height)
        assertEquals(411f / 468f, p.scale, 1e-5f)
    }

    @Test
    fun `a taller screen scales by width`() {
        val p = PackScreen.DEFAULT.place(400f, 800f)!!
        assertEquals(400f / 538f, p.scale, 1e-5f)
    }

    @Test
    fun `native packs and an unmeasured screen are never scaled`() {
        assertNull(PackScreen(538f, 468f, PackScreen.Fit.NATIVE).place(731f, 411f))
        assertNull(PackScreen.DEFAULT.place(0f, 0f))
    }

    @Test
    fun `manifest screen is parsed with fallbacks`() {
        assertEquals(PackScreen.DEFAULT, PackScreen.parse(null))
        assertEquals(PackScreen(640f, 480f), PackScreen.parse(JSONObject("""{"width":640,"height":480}""")))
        assertEquals(PackScreen(538f, 468f, PackScreen.Fit.NATIVE), PackScreen.parse(JSONObject("""{"fit":"native"}""")))
        assertEquals(PackScreen.DEFAULT, PackScreen.parse(JSONObject("""{"width":-5,"height":"big","fit":"stretch"}""")))
    }

    @Test
    fun `a list of sizes picks the one closest in shape to the screen`() {
        val s = PackScreen.parse(JSONArray("""[{"width":538,"height":468},{"width":624,"height":468}]"""))
        assertEquals(PackScreen(538f, 468f, alternates = listOf(PackScreen(624f, 468f))), s)
        assertNull(s.place(538f, 468f)) // the Thor: its own size, native as before
        val p = s.place(512f, 384f)!! // a 4:3 screen: the 4:3 size, scaled with no bands
        assertEquals(624f, p.width)
        assertEquals(468f, p.height)
        assertEquals(384f / 468f, p.scale, 1e-5f)
        assertNull(s.place(640f, 480f)) // within 3% of 624 x 468: native
    }

    @Test
    fun `on a tie in shape the first size wins`() {
        val s = PackScreen.parse(JSONArray("""[{"width":400,"height":300},{"width":800,"height":600}]"""))
        assertEquals(400f, s.place(1000f, 750f)!!.width)
    }

    @Test
    fun `a list keeps each entry's fit and skips what isn't a size`() {
        val s = PackScreen.parse(JSONArray("""[7,{"width":538,"height":468},{"width":400,"height":800,"fit":"native"}]"""))
        assertEquals(538f, s.width)
        assertNull(s.place(400f, 900f)) // portrait: the native entry
        assertEquals(PackScreen.DEFAULT, PackScreen.parse(JSONArray("[]")))
        assertEquals(PackScreen.DEFAULT, PackScreen.parse("big"))
    }

    @Test
    fun `a manifest with a list of screens reads them all`() {
        val m = PackManifest.parse(
            """{"id":"p","name":"P","version":"1.0.0","formatVersion":1,"match":{"gameCode":["BPRE"]},"layout":"layout.json",
               "screen":[{"width":538,"height":468},{"width":624,"height":468}]}""",
        )
        assertEquals(listOf(PackScreen(624f, 468f)), m.screen.alternates)
    }

    @Test
    fun `a manifest without screen gets the default`() {
        val m = PackManifest.parse(
            """{"id":"p","name":"P","version":"1.0.0","formatVersion":1,"match":{"gameCode":["BPRE"]},"layout":"layout.json"}""",
        )
        assertEquals(PackScreen.DEFAULT, m.screen)
    }
}
