package com.khumam.gbaduo.emu

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioTrack

/**
 * Streams interleaved stereo PCM16 from the core to the speaker. Call [pump] once per emulated frame.
 *
 * Latency is kept low and steady:
 * - the core's audio comes out at the speaker's own rate (no resampling in the mixer, and the low-latency path);
 * - a small rate control nudges that rate by at most [MAX_DRIFT] so the speaker's buffer stays near [TARGET_MS].
 *   The game is paced by the system clock and the speaker by its own; without this the buffer drifts until it is
 *   full (the sound lags the picture by the whole buffer) or empty (crackles). 0.5% is far below what an ear hears.
 */
class AudioOut {
    /** What the core is asked to produce (NativeCore.setAudioRate), in frames a second. */
    val sampleRate: Int = AudioTrack.getNativeOutputSampleRate(AudioManager.STREAM_MUSIC)
        .takeIf { it in MIN_RATE..MAX_RATE } ?: FALLBACK_RATE

    private val minBufferFrames = AudioTrack.getMinBufferSize(
        sampleRate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT,
    ).coerceAtLeast(0) / 4

    /** Where the rate control starts holding the queued audio: a few frames of slack for an uneven frame. */
    private val baseTargetFrames = maxOf(minBufferFrames, sampleRate * TARGET_MS / 1000)

    /**
     * Where the rate control holds the queued audio now. A device that keeps running dry (a slow phone, a long frame)
     * gets more slack, a step at a time up to [maxTargetFrames]; it never shrinks during a session, so a device that
     * doesn't run dry keeps the base latency.
     */
    private var targetFrames = baseTargetFrames

    private val track = AudioTrack.Builder()
        .setAudioAttributes(
            AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                .build(),
        )
        .setAudioFormat(
            AudioFormat.Builder()
                .setSampleRate(sampleRate)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .build(),
        )
        // Room above the target so a write never waits in normal play; the rate control keeps it from filling.
        .setBufferSizeInBytes(maxOf(minBufferFrames * 2, baseTargetFrames * 3) * 4)
        .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
        .setTransferMode(AudioTrack.MODE_STREAM)
        .build()
        // A low-latency track may start with a usable size far below what was allocated; the target needs all of it,
        // or writes would wait (and the rate control could never reach its target).
        .also { t -> runCatching { t.setBufferSizeInFrames(t.bufferCapacityInFrames) } }

    /** The most slack [targetFrames] may grow to: two thirds of the track, so a write still never waits. */
    private val maxTargetFrames = maxOf(baseTargetFrames, track.bufferCapacityInFrames * 2 / 3)
    private var lastUnderruns = 0
    private var lastRaiseNanos = 0L

    private val scratch = ShortArray(8192)
    private val stretch = AudioStretch()
    private val stretched = ShortArray(8192)
    private var lastSpeed = 1

    // Frames handed to the track since [headBase] was taken; queued = written - (head - headBase).
    private var written = 0L
    private var headBase = 0
    private var rate = sampleRate.toDouble()

    /** On the emu thread, after the core is loaded: the core produces at the speaker's rate from here on. */
    fun start() {
        NativeCore.setAudioRate(sampleRate.toDouble())
        track.play()
        restart()
    }

    fun stop() = track.stop()
    fun release() = track.release()

    /** The game paused: hold what is queued instead of letting it play out after the picture stopped. */
    fun pause() = track.pause()

    /**
     * The game resumed: start again from an empty track refilled to the target. Playing on from where it paused threw
     * the written / played count off (the Thor measured 210 ms queued for ~20 s after a resume); the few ms of sound
     * left from before the pause are not worth that.
     */
    fun resume() = restart()

    /** Empties the track and refills it to the target with silence, so playback starts with its slack in place. */
    private fun restart() {
        track.pause()
        track.flush()
        track.play()
        headBase = track.playbackHeadPosition
        written = 0
        prime(targetFrames)
        setRate(sampleRate.toDouble())
        syncUnderruns() // an empty moment while starting or flushing is not a stall
    }

    private fun syncUnderruns() {
        lastUnderruns = runCatching { track.underrunCount }.getOrDefault(lastUnderruns)
    }

    private fun prime(frames: Int) {
        var left = frames
        val silence = ShortArray(minOf(frames, 2048) * 2)
        while (left > 0) {
            val n = minOf(left, silence.size / 2)
            val done = track.write(silence, 0, n * 2, AudioTrack.WRITE_NON_BLOCKING)
            if (done <= 0) break
            written += done / 2
            left -= done / 2
        }
    }

    /** Frames written but not played yet. The head is a 32-bit frame count that wraps; the difference doesn't care. */
    private fun queued(): Long {
        val head = track.playbackHeadPosition
        val played = (head - headBase).toLong().and(0xFFFFFFFFL)
        if (played > written) {
            // The head can't pass what was written; it did (the track reset its position): count from here.
            headBase = head
            written = 0
            return 0
        }
        return written - played
    }

    private fun setRate(value: Double) {
        if (value == rate) return
        rate = value
        NativeCore.setAudioRate(value)
    }

    /**
     * Drains available audio from the core and plays it. While the core runs [speed] times too fast, the audio is
     * stretched back to normal pitch (the music's tempo still follows the game); call it after every emulated frame.
     */
    fun pump(speed: Int = 1) {
        if (speed != lastSpeed) {
            stretch.reset()
            // Leaving fast-forward: drop the stretched backlog so the sound is back with the picture at once.
            if (lastSpeed > 1 && speed <= 1) restart()
            if (speed > 1) setRate(sampleRate.toDouble())
            lastSpeed = speed
        }
        val frames = NativeCore.audio(scratch)
        if (frames <= 0) return
        if (speed <= 1) {
            val queuedBefore = queued()
            val underruns = runCatching { track.underrunCount }.getOrDefault(lastUnderruns)
            val ranDry = queuedBefore <= 0 || underruns > lastUnderruns
            lastUnderruns = underruns
            if (ranDry) raiseTarget()
            // Ran dry (a long stall on a slow device): put the slack back, or every later frame would crackle too.
            if (queuedBefore <= 0) prime(targetFrames / 2)
            val done = track.write(scratch, 0, frames * 2)
            if (done > 0) written += done / 2
            steer()
            return
        }
        val out = stretch.process(scratch, frames, speed, stretched)
        // Never block the emulator on the speaker while fast-forwarding: what doesn't fit is dropped.
        if (out > 0) {
            val done = track.write(stretched, 0, out * 2, AudioTrack.WRITE_NON_BLOCKING)
            if (done > 0) written += done / 2
        }
    }

    /** Drains the core's audio without playing it (frames replayed while rewinding). */
    fun discard() {
        NativeCore.audio(scratch)
    }

    /** The speaker ran dry: allow [RAISE_MS] more slack, at most once per [RAISE_COOLDOWN_NS] (one stall, one step). */
    private fun raiseTarget() {
        val now = System.nanoTime()
        if (targetFrames >= maxTargetFrames || now - lastRaiseNanos < RAISE_COOLDOWN_NS) return
        lastRaiseNanos = now
        targetFrames = minOf(maxTargetFrames, targetFrames + sampleRate * RAISE_MS / 1000)
    }

    /** Below the target: produce a touch more; above it: a touch less. Proportional, capped at [MAX_DRIFT]. */
    private fun steer() {
        val error = ((targetFrames - queued()).toDouble() / targetFrames).coerceIn(-1.0, 1.0)
        // Quantised so a steady buffer doesn't set the rate every frame.
        val adjust = Math.round(error * MAX_DRIFT * STEPS) / STEPS.toDouble()
        setRate(sampleRate * (1.0 + adjust))
    }

    private companion object {
        const val MIN_RATE = 32000
        const val MAX_RATE = 48000
        const val FALLBACK_RATE = 48000
        const val TARGET_MS = 50
        const val MAX_DRIFT = 0.005
        const val STEPS = 10_000
        const val RAISE_MS = 10
        const val RAISE_COOLDOWN_NS = 2_000_000_000L
    }
}
