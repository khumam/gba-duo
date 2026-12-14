package com.khumam.gbaduo.emu

import android.content.Context
import android.content.res.AssetManager
import android.opengl.GLES20
import android.opengl.GLES30
import android.opengl.GLSurfaceView
import android.util.AttributeSet
import android.util.Log
import android.os.Handler
import android.os.Looper
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import kotlin.math.roundToInt
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicReference
import javax.microedition.khronos.egl.EGL10
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.egl.EGLContext
import javax.microedition.khronos.egl.EGLDisplay
import javax.microedition.khronos.opengles.GL10

private const val TAG = "GameView"

/** Largest offscreen texture side for sharp scaling; anything bigger draws directly. */
private const val MAX_PRESCALE_SIDE = 4096

/** How long the game's frame takes to zoom between its two places when Wide view switches the picture's size. */
private const val ZOOM_NANOS = 340_000_000L

/** The picture height [TiltShift.maxRadius] is given for; the blur scales with the picture. */
private const val TILT_REFERENCE_HEIGHT = 960f

private const val EGL_CONTEXT_CLIENT_VERSION = 0x3098

/** Parses and translates library shaders off the GL thread: one daemon thread shared by every [GameView], so none outlives its view. */
private val PREPARE_THREAD = Executors.newSingleThreadExecutor { Thread(it, "slang-prepare").apply { isDaemon = true } }

/** What a prepare for [path] gave: a plan handle, or 0 and [error]. */
private class Prepared(val path: String, val plan: Long, val error: String?)

/**
 * Blit of the emulator's RGBA8888 framebuffer (240x160 for GBA, 160x144 for GB/GBC) in the
 * chosen [AspectRatio], with a swappable post-process shader.
 */
class GameView(context: Context, attrs: AttributeSet? = null) : GLSurfaceView(context, attrs) {

    @Volatile var frameBuffer: ByteBuffer? = null
    private val renderer = Renderer(context.assets, ShaderLibrary.of(context).root)

    /** Call before setting [frameBuffer]; the size of the core's video output in pixels. */
    fun setVideoSize(width: Int, height: Int) {
        if (renderer.zoomTracking && renderer.videoSize != width to height) renderer.zoomRequested = true
        renderer.videoSize = width to height
    }

    /**
     * Thread-safe: while [enabled], a change of the picture's size (Wide view switching to or from the game's own
     * picture) zooms the game's frame from where it was to where it goes, easing in and out, instead of jumping.
     */
    fun setSizeZoom(enabled: Boolean) {
        renderer.zoomTracking = enabled
        if (!enabled) renderer.zoomRequested = false
    }

    init {
        setEGLContextClientVersion(2)   // the config chooser; the factory below asks for ES 3 first
        // Library (slang) shaders are translated to GLSL ES 3.x, so try an ES 3 context and fall back to ES 2 (built-in shaders only).
        setEGLContextFactory(object : EGLContextFactory {
            override fun createContext(egl: EGL10, display: EGLDisplay, config: EGLConfig): EGLContext {
                val es3 = egl.eglCreateContext(display, config, EGL10.EGL_NO_CONTEXT, intArrayOf(EGL_CONTEXT_CLIENT_VERSION, 3, EGL10.EGL_NONE))
                if (es3 != null && es3 != EGL10.EGL_NO_CONTEXT) return es3
                return egl.eglCreateContext(display, config, EGL10.EGL_NO_CONTEXT, intArrayOf(EGL_CONTEXT_CLIENT_VERSION, 2, EGL10.EGL_NONE))
            }

            override fun destroyContext(egl: EGL10, display: EGLDisplay, context: EGLContext) {
                egl.eglDestroyContext(display, context)
            }
        })
        setRenderer(renderer)
        renderMode = RENDERMODE_WHEN_DIRTY
    }

    // The last finished frame, copied out of the core's buffer: the core starts drawing the next frame into
    // [frameBuffer] while the GL thread may still be (or, after a setting change, again) uploading, which tore the picture.
    // Three copies, so neither thread waits on the other's work: the emu thread fills [back] with no lock held, then
    // swaps it with [ready]; the GL thread swaps [ready] into [glFrame] and uploads that with no lock held. The lock
    // only guards the swaps (the GPU upload used to hold it, and the emu thread waited for it every frame).
    private val frameLock = Any()
    private var back: ByteBuffer? = null       // emu thread only
    private var ready: ByteBuffer? = null      // under frameLock
    private var readyWidth = 0
    private var readyHeight = 0
    private var readySeq = 0L       // bumped for every frame the core finishes, so the GL thread uploads (and filters) each once

    /** Call from the emu thread after each frame; keeps a copy of it and schedules a redraw on the GL thread. */
    fun postFrame() {
        val source = frameBuffer
        val (width, height) = renderer.videoSize
        val bytes = width * height * 4
        if (source != null && bytes > 0 && bytes <= source.capacity()) {
            val copy = back?.takeIf { it.capacity() >= bytes }
                ?: ByteBuffer.allocateDirect(source.capacity()).order(ByteOrder.nativeOrder())
            // Only this thread reads [frameBuffer], so its position and limit are set directly (no view per frame).
            source.clear()
            source.limit(bytes)
            copy.clear()
            copy.put(source)
            copy.clear()
            source.clear()
            synchronized(frameLock) {
                back = ready
                ready = copy
                readyWidth = width
                readyHeight = height
                readySeq++
            }
        }
        requestRender()
    }

    override fun onDetachedFromWindow() {
        super.onDetachedFromWindow()
        renderer.discardPrepared()
    }

    /** Thread-safe; the switch happens on the GL thread before the next frame draws. */
    fun setShader(choice: ShaderChoice) {
        renderer.pendingChoice = choice
        requestRender()
    }

    /** Called on the main thread with the first error line when a library shader could not be loaded; the previous shader stays. */
    @Volatile var onShaderError: ((String) -> Unit)? = null

    /** Thread-safe; read by the GL thread on the next frame. */
    fun setColorCorrection(correction: ColorCorrection) {
        renderer.colorMode = correction.mode
        requestRender()
    }

    /** The surface's size in pixels (0 x 0 until it exists), for [WideView]. Thread-safe. */
    val surfaceSize: Pair<Int, Int> get() = renderer.surfaceWidth to renderer.surfaceHeight

    /** [surfaceSize]'s parts, for the emu thread's every-frame check (no Pair per frame). Thread-safe. */
    val surfaceWidth: Int get() = renderer.surfaceWidth
    val surfaceHeight: Int get() = renderer.surfaceHeight

    val integerScaling: Boolean get() = renderer.integerScale

    val aspectRatio: AspectRatio get() = renderer.aspect

    /** Thread-safe; read by the GL thread on the next frame. */
    fun setIntegerScaling(enabled: Boolean) {
        renderer.integerScale = enabled
        requestRender()
    }

    /** Thread-safe: shows the picture in [aspect] instead of the chosen one (null: the chosen one). Used by wide view. */
    fun setAspectOverride(aspect: AspectRatio?) {
        renderer.aspectOverride = aspect
        requestRender()
    }

    /** Thread-safe; read by the GL thread on the next frame. */
    fun setAspectRatio(aspect: AspectRatio) {
        renderer.aspect = aspect
        requestRender()
    }

    /** Thread-safe; read by the GL thread on the next frame. */
    fun setTiltShift(tilt: TiltShift) {
        renderer.tiltShift = tilt
        requestRender()
    }

    /** The richer, warmer colour grade on the plain picture. Thread-safe; read by the GL thread on the next frame. */
    fun setAmbient(on: Boolean) {
        renderer.ambient = on
        requestRender()
    }

    /** Where the game's floor is (game pixels, see [NativeCore.layerWorld]), so the clouds stay put on it. Thread-safe. */
    fun setWorld(x: Int, y: Int) {
        renderer.worldX = x
        renderer.worldY = y
    }

    /** The pack's look while Ambient is on (game.lua's `ambient()`), or null: the plain picture. Thread-safe. */
    fun setLook(look: AmbientLook?) {
        renderer.look = look
        requestRender()
    }

    /** The frame's alpha is the layer probe's depth map: the ambient light uses it. Thread-safe. */
    fun setDepthLighting(on: Boolean) {
        renderer.depthLighting = on
        requestRender()
    }

    private inner class Renderer(private val assets: AssetManager, private val libraryRoot: File) : GLSurfaceView.Renderer {
        @Volatile var pendingChoice: ShaderChoice = ShaderChoice.OFF
        @Volatile var es3 = false
        @Volatile var colorMode = 0f
        @Volatile var ambient = false
        @Volatile var look: AmbientLook? = null
        @Volatile var depthLighting = false
        @Volatile var worldX = 0
        @Volatile var worldY = 0
        private val startNanos = System.nanoTime()
        @Volatile var integerScale = false
        @Volatile var aspect = AspectRatio.ORIGINAL
        @Volatile var aspectOverride: AspectRatio? = null
        @Volatile var tiltShift = TiltShift.OFF
        @Volatile var videoSize: Pair<Int, Int> = 240 to 160
        @Volatile var zoomTracking = false
        @Volatile var zoomRequested = false

        // Size of the frame onDrawFrame last uploaded (GL thread only).
        private var frameWidth = 0
        private var frameHeight = 0

        // Which frame [texture] holds and the size its storage was given: a redraw with no new frame (a setting, the zoom,
        // a paused game) uploads nothing, and a new frame of the same size goes in with glTexSubImage2D.
        private var uploadedSeq = -1L
        private var uploadedWidth = 0
        private var uploadedHeight = 0

        // The frame this thread owns (taken from [ready]); it stays here, so a new GL context can upload it again.
        private var glFrame: ByteBuffer? = null
        private var glWidth = 0
        private var glHeight = 0
        private var glSeq = 0L

        // The zoom: the game frame's rectangle (x, y, width, height in GL window pixels) as last shown, and the
        // animation from [zoomFrom] to wherever it should be now, drawn through an offscreen picture the size of the screen.
        private var shownRect: FloatArray? = null
        private var zoomFrom = FloatArray(4)
        private var zoomStart = 0L
        private var zooming = false
        private var composeProgram = 0
        private var composePositionHandle = 0
        private var composeTexture = 0
        private var composeFbo = 0
        private var composeWidth = 0
        private var composeHeight = 0

        // The last screen shown while the picture was a Wide view one, kept to zoom out of when the game's own picture takes over.
        private var snapTexture = 0
        private var snapWidth = 0
        private var snapHeight = 0
        private var snapValid = false
        private var lastWasWide = false
        private var zoomingIn = false

        private var activeShader: ShaderPreset? = null
        private var activeChoice: ShaderChoice? = null

        // The library shader chain (native). prepare runs off the GL thread; instantiate and render on it.
        private var chain = 0L
        private var chainTexture = 0
        private var chainWidth = 0
        private var chainHeight = 0
        private var chainFrame = 0
        private var chainActive = false
        private var chainSeq = -1L          // the frame [chainTexture] shows; -1: none yet (a new chain)
        private var preparingPath: String? = null
        private val prepared = AtomicReference<Prepared?>(null)
        private val mainHandler = Handler(Looper.getMainLooper())
        private var program = 0
        private var texture = 0
        private var positionHandle = 0
        private var texSizeHandle = -1
        private var outputSizeHandle = -1
        private var colorModeHandle = -1
        private var ambientHandle = -1
        private var lookHandle = -1
        private var ambientLookHandle = -1
        private var viewHandle = -1
        private val viewport = IntArray(4)
        private var blitProgram = 0
        private var blitPositionHandle = 0
        private var blitSrcSizeHandle = -1
        private var blitDstSizeHandle = -1
        private var prescaleTexture = 0
        private var prescaleFbo = 0
        private var prescaleWidth = 0
        private var prescaleHeight = 0
        private var prescaleReady = false
        private var tiltProgram = 0
        private var ambientProgram = 0
        private var ambientPositionHandle = 0
        private var ambientPixelHandle = -1
        private var ambientDepthHandle = -1
        private var ambientGameLumaHandle = -1
        private var ambientWorldHandle = -1
        private var ambientTimeHandle = -1
        private var tiltPositionHandle = 0
        private var tiltAxisHandle = -1
        private var tiltRadiusHandle = -1
        private var tiltFocusHandle = -1
        private val tiltTextures = IntArray(2)
        private val tiltFbos = IntArray(2)
        private var tiltWidth = 0
        private var tiltHeight = 0
        private var tiltReady = false
        @Volatile var surfaceWidth = 0
        @Volatile var surfaceHeight = 0
        private lateinit var vertexBuffer: FloatBuffer

        override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
            // A new GL context: the old chain's objects are gone with the old one. Free it before creating anything here,
            // so deleting its stale names cannot touch a new object, and let the choice be applied again.
            if (chain != 0L) SlangChain.abandon(chain)
            chain = 0L
            chainSeq = -1L
            uploadedSeq = -1L
            uploadedWidth = 0
            uploadedHeight = 0
            chainTexture = 0
            chainWidth = 0
            chainHeight = 0
            activeChoice = null
            preparingPath = null
            val major = IntArray(1)
            GLES20.glGetIntegerv(GLES30.GL_MAJOR_VERSION, major, 0)
            GLES20.glGetError()
            es3 = major[0] >= 3

            val textures = IntArray(1)
            GLES20.glGenTextures(1, textures, 0)
            texture = textures[0]
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_NEAREST)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_NEAREST)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)

            // Clip-space quad; each preset's vertex shader derives texCoord from `position` itself.
            val values = floatArrayOf(-1f, -1f, 1f, -1f, -1f, 1f, 1f, 1f)
            vertexBuffer = ByteBuffer.allocateDirect(values.size * 4)
                .order(ByteOrder.nativeOrder())
                .asFloatBuffer()
                .apply { put(values); position(0) }

            applyShader(ShaderPreset.OFF)
            setUpPrescale()
            setUpTilt()
            setUpCompose()
        }

        override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
            surfaceWidth = width
            surfaceHeight = height
        }

        /** Viewport in the chosen [AspectRatio] (whole-number scaled if enabled), centered; black bars on the rest. */
        private fun applyViewport(videoWidth: Int, videoHeight: Int) {
            val (width, height) = ScreenFit.viewport(surfaceWidth, surfaceHeight, videoWidth, videoHeight, aspectOverride ?: aspect, integerScale)
            GLES20.glViewport((surfaceWidth - width) / 2, (surfaceHeight - height) / 2, width, height)
        }

        override fun onDrawFrame(gl: GL10?) {
            updateShader()

            var videoWidth: Int
            var videoHeight: Int
            GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            synchronized(frameLock) {
                // Take the newest finished frame; the one this thread held goes back for the emu thread to refill.
                if (readySeq != glSeq && ready != null) {
                    val newest = ready
                    ready = glFrame
                    glFrame = newest
                    glWidth = readyWidth
                    glHeight = readyHeight
                    glSeq = readySeq
                }
            }
            val buffer = glFrame ?: return
            videoWidth = glWidth
            videoHeight = glHeight
            if (videoWidth <= 0 || videoHeight <= 0) return
            if (glSeq != uploadedSeq) {
                buffer.clear()
                if (videoWidth == uploadedWidth && videoHeight == uploadedHeight) {
                    GLES20.glTexSubImage2D(GLES20.GL_TEXTURE_2D, 0, 0, 0, videoWidth, videoHeight, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, buffer)
                } else {
                    GLES20.glTexImage2D(
                        GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, videoWidth, videoHeight, 0,
                        GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, buffer,
                    )
                    uploadedWidth = videoWidth
                    uploadedHeight = videoHeight
                }
                uploadedSeq = glSeq
            }
            frameWidth = videoWidth
            frameHeight = videoHeight

            val size = ScreenFit.viewport(surfaceWidth, surfaceHeight, videoWidth, videoHeight, aspectOverride ?: aspect, integerScale)
            runChain(videoWidth, videoHeight, size)
            val x = (surfaceWidth - size.width) / 2
            val y = (surfaceHeight - size.height) / 2
            val frameRect = frameRect(x, y, size, videoWidth, videoHeight)
            val animated = zoomRect(frameRect)
            val target = if (animated != null && sizeCompose()) composeFbo else 0
            if (target != 0) {
                GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, target)
                GLES20.glViewport(0, 0, surfaceWidth, surfaceHeight)
                GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
            }
            // A picture that isn't a whole-number multiple of the game would get rows and columns of uneven
            // width, and a linear shrink makes edges pop between sharp and soft as it scrolls. Draw it at a whole multiple
            // first and shrink that by exact area, so pixel edges stay crisp and move smoothly.
            val tilt = tiltShift
            val shadows = ambient && look?.lit == true && ambientProgram != 0
            if ((tilt != TiltShift.OFF || shadows) && sizeTilt(size.width, size.height)) {
                // Picture into an offscreen texture; then the ambient shadows (when on), then blurred sideways and up-down
                // (when tilt-shift is on) onto the screen.
                drawPicture(tiltFbos[0], 0, 0, size, videoWidth, videoHeight)
                var from = 0 // which of the two offscreen textures holds the picture now
                if (shadows) {
                    val last = tilt == TiltShift.OFF
                    ambientPass(tiltTextures[from], if (last) target else tiltFbos[1 - from], if (last) x else 0, if (last) y else 0, size, videoWidth, videoHeight)
                    if (!last) from = 1 - from
                }
                if (tilt != TiltShift.OFF) {
                    val radius = tilt.maxRadius * size.height / TILT_REFERENCE_HEIGHT
                    tiltPass(tiltTextures[from], tiltFbos[1 - from], 0, 0, size, 1f, 0f, radius, tilt.focus)
                    tiltPass(tiltTextures[1 - from], target, x, y, size, 0f, 1f, radius, tilt.focus)
                }
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            } else {
                drawPicture(target, x, y, size, videoWidth, videoHeight)
            }
            if (target != 0 && animated != null) {
                if (zoomingIn) drawSnapshotZoomed(animated)
                composeZoomed(animated, frameRect, x, y, size)
            }
            shownRect = animated ?: frameRect
            lastWasWide = pictureIsWide()
            if (zoomTracking && lastWasWide) saveSnapshot()
        }

        private fun pictureIsWide(): Boolean {
            return frameWidth > WideView.FRAME_WIDTH || frameHeight > WideView.FRAME_HEIGHT
        }

        /** The screen as it is now, kept (only while a Wide view picture is up) for a zoom back out of it. */
        private fun saveSnapshot() {
            if (snapTexture == 0 || surfaceWidth <= 0 || surfaceHeight <= 0) return
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, snapTexture)
            if (snapWidth != surfaceWidth || snapHeight != surfaceHeight) {
                GLES20.glTexImage2D(
                    GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGB, surfaceWidth, surfaceHeight, 0,
                    GLES20.GL_RGB, GLES20.GL_UNSIGNED_BYTE, null,
                )
                snapWidth = surfaceWidth
                snapHeight = surfaceHeight
            }
            GLES20.glCopyTexSubImage2D(GLES20.GL_TEXTURE_2D, 0, 0, 0, 0, 0, surfaceWidth, surfaceHeight)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            snapValid = true
        }

        /** The saved screen, moved and scaled so the frame it showed lands on [now]: the old margins zoom away with it. */
        private fun drawSnapshotZoomed(now: FloatArray) {
            val scaleX = now[2] / zoomFrom[2]
            val scaleY = now[3] / zoomFrom[3]
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
            GLES20.glViewport(
                (now[0] - zoomFrom[0] * scaleX).roundToInt(), (now[1] - zoomFrom[1] * scaleY).roundToInt(),
                (surfaceWidth * scaleX).roundToInt(), (surfaceHeight * scaleY).roundToInt(),
            )
            GLES20.glUseProgram(composeProgram)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, snapTexture)
            drawQuad(composePositionHandle)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        }

        /** Where the game's own 240x160 frame sits on the screen: all of the picture, or the middle of a Wide view one. */
        private fun frameRect(x: Int, y: Int, size: ViewportSize, videoWidth: Int, videoHeight: Int): FloatArray {
            val fullW = size.width.toFloat()
            val fullH = size.height.toFloat()
            return floatArrayOf(
                x + fullW * ((videoWidth - WideView.FRAME_WIDTH) / 2) / videoWidth,
                y + fullH * ((videoHeight - WideView.FRAME_HEIGHT) / 2) / videoHeight,
                fullW * WideView.FRAME_WIDTH / videoWidth,
                fullH * WideView.FRAME_HEIGHT / videoHeight,
            )
        }

        /** While a zoom runs: where the frame is now, easing from where it was to [to]; null when nothing is zooming. */
        private fun zoomRect(to: FloatArray): FloatArray? {
            val shown = shownRect
            if (zoomRequested) {
                zoomRequested = false
                if (shown != null && zoomTracking && surfaceWidth > 0 && surfaceHeight > 0) {
                    zoomFrom = shown.copyOf()
                    zoomStart = System.nanoTime()
                    zooming = true
                    zoomingIn = lastWasWide && !pictureIsWide() && snapValid
                }
            }
            if (!zooming) return null
            val t = (System.nanoTime() - zoomStart).toFloat() / ZOOM_NANOS
            if (t >= 1f) {
                zooming = false
                zoomingIn = false
                return null
            }
            // Ease in and out (cubic): slow away from the old place, quick through the middle, slow into the new one.
            val e = if (t < 0.5f) 4f * t * t * t else 1f - (-2f * t + 2f).let { it * it * it } / 2f
            return FloatArray(4) { zoomFrom[it] + (to[it] - zoomFrom[it]) * e }
        }

        /**
         * The finished picture (offscreen, the size of the screen) onto the screen, moved so its frame lands on [now].
         * Only the picture's own rectangle ([x], [y], [size] in the offscreen picture) is drawn, so what is behind it shows around it.
         */
        private fun composeZoomed(now: FloatArray, final: FloatArray, x: Int, y: Int, size: ViewportSize) {
            val scaleX = now[2] / final[2]
            val scaleY = now[3] / final[3]
            val originX = now[0] - final[0] * scaleX
            val originY = now[1] - final[1] * scaleY
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
            GLES20.glViewport(
                originX.roundToInt(), originY.roundToInt(),
                (surfaceWidth * scaleX).roundToInt(), (surfaceHeight * scaleY).roundToInt(),
            )
            GLES20.glEnable(GLES20.GL_SCISSOR_TEST)
            GLES20.glScissor(
                (originX + x * scaleX).roundToInt(), (originY + y * scaleY).roundToInt(),
                (size.width * scaleX).roundToInt(), (size.height * scaleY).roundToInt(),
            )
            GLES20.glUseProgram(composeProgram)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, composeTexture)
            drawQuad(composePositionHandle)
            GLES20.glDisable(GLES20.GL_SCISSOR_TEST)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        }

        /** Gives the offscreen picture the screen's size; false (no zoom) when the GPU won't render into it. */
        private fun sizeCompose(): Boolean {
            if (composeProgram == 0) return false
            if (composeWidth == surfaceWidth && composeHeight == surfaceHeight) return true
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, composeTexture)
            GLES20.glTexImage2D(
                GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, surfaceWidth, surfaceHeight, 0,
                GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null,
            )
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, composeFbo)
            GLES20.glFramebufferTexture2D(
                GLES20.GL_FRAMEBUFFER, GLES20.GL_COLOR_ATTACHMENT0, GLES20.GL_TEXTURE_2D, composeTexture, 0,
            )
            val complete = GLES20.glCheckFramebufferStatus(GLES20.GL_FRAMEBUFFER) == GLES20.GL_FRAMEBUFFER_COMPLETE
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            if (!complete) {
                Log.e(TAG, "Offscreen ${surfaceWidth}x$surfaceHeight not renderable, no zoom")
                composeProgram = 0
                return false
            }
            composeWidth = surfaceWidth
            composeHeight = surfaceHeight
            return true
        }

        private fun setUpCompose() {
            composeWidth = 0
            composeHeight = 0
            zooming = false
            composeProgram = runCatching { buildProgram("shaders/compose/vertex.glsl", "shaders/compose/fragment.glsl", "compose") }
                .getOrElse { error ->
                    Log.e(TAG, "Failed to build compose shader, no zoom", error)
                    return
                }
            composePositionHandle = GLES20.glGetAttribLocation(composeProgram, "position")
            GLES20.glUseProgram(composeProgram)
            GLES20.glUniform1i(GLES20.glGetUniformLocation(composeProgram, "tex"), 0)
            val ids = IntArray(1)
            GLES20.glGenTextures(1, ids, 0)
            composeTexture = ids[0]
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, composeTexture)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glGenFramebuffers(1, ids, 0)
            composeFbo = ids[0]
            GLES20.glGenTextures(1, ids, 0)
            snapTexture = ids[0]
            snapWidth = 0
            snapHeight = 0
            snapValid = false
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, snapTexture)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        }

        /** The game picture, [size] big, with its corner at ([x], [y]) of framebuffer [fbo] (0: the screen). */
        private fun drawPicture(fbo: Int, x: Int, y: Int, size: ViewportSize, videoWidth: Int, videoHeight: Int) {
            // The library chain already drew the picture at the viewport's size: show it 1:1, no whole-number prescale.
            val sharp = !chainActive && !integerScale && prescaleReady && activeShader?.drawsAtScreenSize != true &&
                !ScreenFit.isWholeNumber(size, videoWidth, videoHeight)
            if (sharp && drawPrescaled(fbo, size, x, y, videoWidth, videoHeight)) return

            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, fbo)
            GLES20.glViewport(x, y, size.width, size.height)
            if (chainActive) GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, chainTexture)
            drawGame(videoWidth, videoHeight, size.width, size.height)
            if (chainActive) GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        }

        /** The ambient shadows: [source] drawn into [fbo] (0: the screen) at ([x], [y]) with soft shadows thrown from its dark outlines. */
        private fun ambientPass(source: Int, fbo: Int, x: Int, y: Int, size: ViewportSize, videoWidth: Int, videoHeight: Int) {
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, fbo)
            GLES20.glViewport(x, y, size.width, size.height)
            GLES20.glUseProgram(ambientProgram)
            GLES20.glUniform2f(ambientPixelHandle, 1f / videoWidth, 1f / videoHeight)
            GLES20.glUniform1f(ambientDepthHandle, if (depthLighting) 1f else 0f)
            GLES20.glUniform1f(ambientGameLumaHandle, if (chainActive) 1f else 0f)
            look?.let { GLES20.glUniform4fv(ambientLookHandle, 4, it.light, 0) }
            GLES20.glUniform2f(ambientWorldHandle, worldX.toFloat(), worldY.toFloat())
            GLES20.glUniform1f(ambientTimeHandle, ((System.nanoTime() - startNanos) / 1_000_000L % 3_600_000L) / 1000f)
            GLES20.glActiveTexture(GLES20.GL_TEXTURE1)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture) // the game's own frame, its alpha the depth
            GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, source)
            drawQuad(ambientPositionHandle)
        }

        /** Blurs [source] along ([axisX], [axisY]) into [fbo] (0: the screen) at ([x], [y]). */
        private fun tiltPass(source: Int, fbo: Int, x: Int, y: Int, size: ViewportSize, axisX: Float, axisY: Float, radius: Float, focus: Float) {
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, fbo)
            GLES20.glViewport(x, y, size.width, size.height)
            GLES20.glUseProgram(tiltProgram)
            GLES20.glUniform2f(tiltAxisHandle, axisX / size.width, axisY / size.height)
            GLES20.glUniform1f(tiltRadiusHandle, radius)
            GLES20.glUniform1f(tiltFocusHandle, focus)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, source)
            drawQuad(tiltPositionHandle)
        }

        /** The chosen shader over the whole viewport, [width] by [height] pixels; the game texture must be bound. */
        private fun drawGame(videoWidth: Int, videoHeight: Int, width: Int, height: Int) {
            GLES20.glUseProgram(program)
            if (colorModeHandle >= 0) {
                GLES20.glUniform1f(colorModeHandle, colorMode)
            }
            val graded = if (ambient) look else null
            if (ambientHandle >= 0) {
                GLES20.glUniform1f(ambientHandle, if (graded != null) 1f else 0f)
            }
            if (lookHandle >= 0 && graded != null) {
                GLES20.glUniform4fv(lookHandle, 3, graded.grade, 0)
            }
            if (viewHandle >= 0 && graded != null) {
                GLES20.glGetIntegerv(GLES20.GL_VIEWPORT, viewport, 0)
                GLES20.glUniform4f(viewHandle, viewport[0].toFloat(), viewport[1].toFloat(), viewport[2].toFloat(), viewport[3].toFloat())
            }
            if (texSizeHandle >= 0) {
                GLES20.glUniform2f(texSizeHandle, videoWidth.toFloat(), videoHeight.toFloat())
            }
            if (outputSizeHandle >= 0) {
                GLES20.glUniform2f(outputSizeHandle, width.toFloat(), height.toFloat())
            }
            drawQuad(positionHandle)
        }

        private fun drawQuad(handle: Int) {
            GLES20.glEnableVertexAttribArray(handle)
            GLES20.glVertexAttribPointer(handle, 2, GLES20.GL_FLOAT, false, 0, vertexBuffer)
            GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4)
        }

        /** Game at a whole multiple of its size into an offscreen texture, then area-averaged onto the screen. False: couldn't. */
        private fun drawPrescaled(fbo: Int, size: ViewportSize, x: Int, y: Int, videoWidth: Int, videoHeight: Int): Boolean {
            val factor = ScreenFit.prescale(size, videoWidth, videoHeight)
            val width = videoWidth * factor
            val height = videoHeight * factor
            if (width > MAX_PRESCALE_SIDE || height > MAX_PRESCALE_SIDE || !sizePrescale(width, height)) return false

            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, prescaleFbo)
            GLES20.glViewport(0, 0, width, height)
            drawGame(videoWidth, videoHeight, width, height)
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, fbo)

            GLES20.glViewport(x, y, size.width, size.height)
            GLES20.glUseProgram(blitProgram)
            GLES20.glUniform2f(blitSrcSizeHandle, width.toFloat(), height.toFloat())
            GLES20.glUniform2f(blitDstSizeHandle, size.width.toFloat(), size.height.toFloat())
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, prescaleTexture)
            drawQuad(blitPositionHandle)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            return true
        }

        private fun setUpPrescale() {
            prescaleReady = false
            prescaleWidth = 0
            prescaleHeight = 0
            blitProgram = runCatching { buildProgram("shaders/blit/vertex.glsl", "shaders/blit/fragment.glsl", "blit") }
                .getOrElse { error ->
                    Log.e(TAG, "Failed to build blit shader, sharp scaling off", error)
                    return
                }
            blitPositionHandle = GLES20.glGetAttribLocation(blitProgram, "position")
            GLES20.glUseProgram(blitProgram)
            GLES20.glUniform1i(GLES20.glGetUniformLocation(blitProgram, "tex"), 0)
            blitSrcSizeHandle = GLES20.glGetUniformLocation(blitProgram, "srcSize")
            blitDstSizeHandle = GLES20.glGetUniformLocation(blitProgram, "dstSize")

            val ids = IntArray(1)
            GLES20.glGenTextures(1, ids, 0)
            prescaleTexture = ids[0]
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, prescaleTexture)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_NEAREST)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_NEAREST)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glGenFramebuffers(1, ids, 0)
            prescaleFbo = ids[0]
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            prescaleReady = true
        }

        private fun setUpTilt() {
            tiltReady = false
            tiltWidth = 0
            tiltHeight = 0
            tiltProgram = runCatching { buildProgram("shaders/tilt/vertex.glsl", "shaders/tilt/fragment.glsl", "tilt") }
                .getOrElse { error ->
                    Log.e(TAG, "Failed to build tilt-shift shader, blur off", error)
                    return
                }
            tiltPositionHandle = GLES20.glGetAttribLocation(tiltProgram, "position")
            GLES20.glUseProgram(tiltProgram)
            GLES20.glUniform1i(GLES20.glGetUniformLocation(tiltProgram, "tex"), 0)
            tiltAxisHandle = GLES20.glGetUniformLocation(tiltProgram, "axis")
            tiltRadiusHandle = GLES20.glGetUniformLocation(tiltProgram, "maxRadius")
            tiltFocusHandle = GLES20.glGetUniformLocation(tiltProgram, "focus")

            GLES20.glGenTextures(2, tiltTextures, 0)
            GLES20.glGenFramebuffers(2, tiltFbos, 0)
            for (texId in tiltTextures) {
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texId)
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
            }
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            tiltReady = true
            setUpAmbient()
        }

        private fun setUpAmbient() {
            ambientProgram = runCatching { buildProgram("shaders/tilt/vertex.glsl", "shaders/ambient/fragment.glsl", "ambient") }
                .getOrElse { error ->
                    Log.e(TAG, "Failed to build ambient shadow shader, shadows off", error)
                    0
                }
            if (ambientProgram == 0) return
            ambientPositionHandle = GLES20.glGetAttribLocation(ambientProgram, "position")
            GLES20.glUseProgram(ambientProgram)
            GLES20.glUniform1i(GLES20.glGetUniformLocation(ambientProgram, "tex"), 0)
            ambientPixelHandle = GLES20.glGetUniformLocation(ambientProgram, "pixel")
            GLES20.glUniform1i(GLES20.glGetUniformLocation(ambientProgram, "depthTex"), 1)
            ambientDepthHandle = GLES20.glGetUniformLocation(ambientProgram, "useDepth")
            ambientGameLumaHandle = GLES20.glGetUniformLocation(ambientProgram, "gameLuma")
            ambientLookHandle = GLES20.glGetUniformLocation(ambientProgram, "look")
            ambientWorldHandle = GLES20.glGetUniformLocation(ambientProgram, "world")
            ambientTimeHandle = GLES20.glGetUniformLocation(ambientProgram, "time")
        }

        /** Gives both offscreen textures this size; false (and the blur off) when the GPU won't render into them. */
        private fun sizeTilt(width: Int, height: Int): Boolean {
            if (!tiltReady) return false
            if (width == tiltWidth && height == tiltHeight) return true
            var complete = true
            for (i in 0..1) {
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, tiltTextures[i])
                GLES20.glTexImage2D(
                    GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, width, height, 0,
                    GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null,
                )
                GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, tiltFbos[i])
                GLES20.glFramebufferTexture2D(
                    GLES20.GL_FRAMEBUFFER, GLES20.GL_COLOR_ATTACHMENT0, GLES20.GL_TEXTURE_2D, tiltTextures[i], 0,
                )
                complete = complete && GLES20.glCheckFramebufferStatus(GLES20.GL_FRAMEBUFFER) == GLES20.GL_FRAMEBUFFER_COMPLETE
            }
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            if (!complete) {
                Log.e(TAG, "Offscreen ${width}x$height not renderable, tilt-shift off")
                tiltReady = false
                return false
            }
            tiltWidth = width
            tiltHeight = height
            return true
        }

        /** Gives the offscreen texture this size; false (and sharp scaling off) when the GPU won't render into it. */
        private fun sizePrescale(width: Int, height: Int): Boolean {
            if (width == prescaleWidth && height == prescaleHeight) return true
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, prescaleTexture)
            GLES20.glTexImage2D(
                GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, width, height, 0,
                GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null,
            )
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, prescaleFbo)
            GLES20.glFramebufferTexture2D(
                GLES20.GL_FRAMEBUFFER, GLES20.GL_COLOR_ATTACHMENT0, GLES20.GL_TEXTURE_2D, prescaleTexture, 0,
            )
            val complete = GLES20.glCheckFramebufferStatus(GLES20.GL_FRAMEBUFFER) == GLES20.GL_FRAMEBUFFER_COMPLETE
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            if (!complete) {
                Log.e(TAG, "Offscreen ${width}x$height not renderable, sharp scaling off")
                prescaleReady = false
                return false
            }
            prescaleWidth = width
            prescaleHeight = height
            return true
        }

        /** Moves from the shader running to the one asked for, keeping the running one when the new one cannot start. */
        private fun updateShader() {
            val wanted = pendingChoice
            if (wanted != activeChoice) {
                when (val route = ShaderRoute.pick(wanted, es3, chainCreated = false, error = null)) {
                    is ShaderRoute.Builtin -> {
                        destroyChain()
                        applyShader(route.preset)
                        if (pendingChoice == wanted) activeChoice = wanted
                        preparingPath = null
                    }
                    is ShaderRoute.KeepPrevious -> {
                        val library = wanted as ShaderChoice.Library
                        if (!es3) {
                            reportError(route.error ?: "Shader unavailable")
                            pendingChoice = activeChoice ?: ShaderChoice.OFF
                        } else if (preparingPath != library.path) {
                            preparingPath = library.path
                            val root = libraryRoot
                            val path = library.path
                            PREPARE_THREAD.execute {
                                val result = runCatching { SlangChain.prepare(root, path) }.fold(
                                    { plan -> if (plan == 0L) Prepared(path, 0L, SlangChain.lastError()) else Prepared(path, plan, null) },
                                    { e -> Prepared(path, 0L, e.message ?: e.javaClass.simpleName) },
                                )
                                // A result nobody picked up yet is replaced: free its plan.
                                prepared.getAndSet(result)?.let { if (it.plan != 0L) SlangChain.discard(it.plan) }
                                requestRender()
                            }
                        }
                    }
                    is ShaderRoute.Chain -> Unit
                }
            }
            val done = prepared.getAndSet(null) ?: return
            if (done.path != preparingPath) {
                // Prepared for a pick the player has since moved away from.
                if (done.plan != 0L) SlangChain.discard(done.plan)
                return
            }
            preparingPath = null
            if (done.plan != 0L) {
                finishChain(done.path, done.plan)
            } else if (pendingChoice == ShaderChoice.Library(done.path)) {
                reportError(done.error ?: "Shader unavailable")
                pendingChoice = activeChoice ?: ShaderChoice.OFF
            }
        }

        /** Frees a prepared plan nobody will use; the view is going away. */
        fun discardPrepared() {
            prepared.getAndSet(null)?.let { if (it.plan != 0L) SlangChain.discard(it.plan) }
        }

        /** A prepared plan arrived: build its GL objects, and switch to it only if it is still what the player wants. */
        private fun finishChain(path: String, plan: Long) {
            if (pendingChoice != ShaderChoice.Library(path)) {
                SlangChain.discard(plan)
                return
            }
            val handle = SlangChain.instantiate(plan)
            if (handle == 0L) {
                reportError(SlangChain.lastError())
                pendingChoice = activeChoice ?: ShaderChoice.OFF
                return
            }
            destroyChain()
            chain = handle
            chainFrame = 0
            chainSeq = -1L
            applyShader(ShaderPreset.OFF)   // the chain's picture is shown by the plain program, so colour, ambient and tilt-shift still apply
            activeChoice = ShaderChoice.Library(path)
        }

        private fun destroyChain() {
            if (chain != 0L) SlangChain.destroy(chain)
            chain = 0L
            chainActive = false
        }

        private fun reportError(message: String) {
            val first = message.lineSequence().firstOrNull { it.isNotBlank() } ?: message
            Log.e(TAG, "Library shader: $first")
            mainHandler.post { onShaderError?.invoke(first) }
        }

        /**
         * Draws the frame through the chain into [chainTexture], sized to the viewport; sets [chainActive]. Only for a new
         * frame or size: a redraw of the same one shows the last result, so history, feedback and FrameCount move once per
         * emulated frame (and a paused game costs no chain passes).
         */
        private fun runChain(videoWidth: Int, videoHeight: Int, size: ViewportSize) {
            chainActive = false
            if (chain == 0L || size.width <= 0 || size.height <= 0) return
            val resized = chainTexture == 0 || chainWidth != size.width || chainHeight != size.height
            if (!resized && chainSeq == uploadedSeq) {
                chainActive = true
                return
            }
            if (resized) {
                // A new texture for a new size, not a re-specified one: some GPU drivers keep rendering into the old storage
                // of a texture whose size changes after it has been a framebuffer target.
                val ids = IntArray(1)
                if (chainTexture != 0) {
                    ids[0] = chainTexture
                    GLES20.glDeleteTextures(1, ids, 0)
                }
                GLES20.glGenTextures(1, ids, 0)
                chainTexture = ids[0]
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, chainTexture)
                GLES20.glTexImage2D(
                    GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, size.width, size.height, 0,
                    GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null,
                )
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_NEAREST)
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_NEAREST)
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
                GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
                chainWidth = size.width
                chainHeight = size.height
            }
            SlangChain.render(chain, texture, videoWidth, videoHeight, chainTexture, size.width, size.height, chainFrame++)
            chainSeq = uploadedSeq
            chainActive = true
        }

        /** Compiles+links [preset]; on failure logs and keeps whatever program was already active. */
        private fun applyShader(preset: ShaderPreset) {
            val newProgram = runCatching { buildProgram(preset) }.getOrElse { error ->
                Log.e(TAG, "Failed to build shader '${preset.id}', keeping previous", error)
                null
            }
            if (newProgram == null) {
                pendingChoice = activeChoice ?: ShaderChoice.OFF
                return
            }

            if (program != 0) {
                GLES20.glDeleteProgram(program)
            }
            program = newProgram
            activeShader = preset
            positionHandle = GLES20.glGetAttribLocation(program, "position")

            GLES20.glUseProgram(program)
            GLES20.glUniform1i(GLES20.glGetUniformLocation(program, "tex"), 0)
            // Set per frame in onDrawFrame, since the video size depends on the loaded game.
            texSizeHandle = GLES20.glGetUniformLocation(program, "texSize")
            outputSizeHandle = GLES20.glGetUniformLocation(program, "outputSize")
            colorModeHandle = GLES20.glGetUniformLocation(program, "ccMode")
            ambientHandle = GLES20.glGetUniformLocation(program, "ccAmbient")
            viewHandle = GLES20.glGetUniformLocation(program, "ccView")
            lookHandle = GLES20.glGetUniformLocation(program, "ccLook")
            for ((name, value) in preset.uniforms) {
                val loc = GLES20.glGetUniformLocation(program, name)
                if (loc >= 0) {
                    GLES20.glUniform1f(loc, value)
                }
            }
        }

        private fun buildProgram(preset: ShaderPreset): Int = buildProgram(preset.vertexAsset, preset.fragmentAsset, preset.id)

        private fun buildProgram(vertexAsset: String, fragmentAsset: String, name: String): Int {
            val vertexSource = assets.open(vertexAsset).bufferedReader().use { it.readText() }
            val correction = assets.open("shaders/color_correction.glsl").bufferedReader().use { it.readText() }
            // Every fragment shader opens with this exact line; the correction goes right after it.
            val fragmentSource = assets.open(fragmentAsset).bufferedReader().use { it.readText() }
                .replaceFirst("precision mediump float;", "precision mediump float;\n$correction")

            val vertex = compileShader(GLES20.GL_VERTEX_SHADER, vertexSource)
            val fragment = compileShader(GLES20.GL_FRAGMENT_SHADER, fragmentSource)
            val program = GLES20.glCreateProgram()
            GLES20.glAttachShader(program, vertex)
            GLES20.glAttachShader(program, fragment)
            GLES20.glLinkProgram(program)

            val linked = IntArray(1)
            GLES20.glGetProgramiv(program, GLES20.GL_LINK_STATUS, linked, 0)
            GLES20.glDeleteShader(vertex)
            GLES20.glDeleteShader(fragment)
            if (linked[0] == 0) {
                val log = GLES20.glGetProgramInfoLog(program)
                GLES20.glDeleteProgram(program)
                error("Link failed for '$name': $log")
            }
            return program
        }

        private fun compileShader(type: Int, source: String): Int {
            val shader = GLES20.glCreateShader(type)
            GLES20.glShaderSource(shader, source)
            GLES20.glCompileShader(shader)
            val compiled = IntArray(1)
            GLES20.glGetShaderiv(shader, GLES20.GL_COMPILE_STATUS, compiled, 0)
            if (compiled[0] == 0) {
                val log = GLES20.glGetShaderInfoLog(shader)
                GLES20.glDeleteShader(shader)
                error("Compile failed: $log")
            }
            return shader
        }
    }
}
