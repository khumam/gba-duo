package com.khumam.gbaduo.companion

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
    fun `a manifest without screen gets the default`() {
        val m = PackManifest.parse(
            """{"id":"p","name":"P","version":"1.0.0","formatVersion":1,"match":{"gameCode":["BPRE"]},"layout":"layout.json"}""",
        )
        assertEquals(PackScreen.DEFAULT, m.screen)
    }
}
