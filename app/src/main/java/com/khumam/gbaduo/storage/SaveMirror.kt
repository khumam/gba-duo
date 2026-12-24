package com.khumam.gbaduo.storage

import android.content.Context
import android.util.Log
import java.io.File
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executor
import java.util.concurrent.Executors
import java.util.concurrent.RejectedExecutionException
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

/**
 * One play session's link between the game's private folder and the save folder.
 * The game always runs on the private copy; this copies it out as it changes.
 *
 * - [syncIn] before the core loads: takes in newer saves from the folder (another device).
 * - [requestOut] after the game saves, after a save state, on pause: copies out, on one
 *   background thread, merging requests that pile up.
 * - [finish] on quit: one last copy out.
 *
 * Every step is skipped quietly when the folder can't be reached (SD card out); the
 * game plays on from the private copy and [onUnavailable] fires once.
 */
class SaveMirror private constructor(
    private val context: Context,
    private val storage: GameStorage,
    private val rootId: String,
    private val romFileName: String,
) {
    /** Called once per session, on a background thread, if the folder can't be reached. */
    @Volatile var onUnavailable: (() -> Unit)? = null

    private val executor = Executors.newSingleThreadExecutor { r -> Thread(r, "gbaduo-save-mirror") }
    private val outQueued = AtomicBoolean(false)
    @Volatile var onPartialFailure: ((Int) -> Unit)? = null
    @Volatile var onRecovered: (() -> Unit)? = null
    @Volatile var failed = false
        private set

    /** Blocking. False when the folder couldn't be reached (the private copy is used as is). */
    fun syncIn(): Boolean {
        var ok = false
        // A provider may ignore interruptions. Keep ownership until it actually returns.
        val worker = Executors.newSingleThreadExecutor()
        try {
            pending.schedule(storage.dir, worker) { ok = run(SaveSync.Direction.BOTH) }
        } finally {
            worker.shutdown()
        }
        awaitIdle(storage)
        return ok
    }

    /** Copies changes out soon, off the caller's thread. */
    fun requestOut() {
        if (!outQueued.compareAndSet(false, true)) return
        runCatching {
            executor.execute {
                outQueued.set(false)
                run(SaveSync.Direction.OUT)
            }
        }.onFailure { outQueued.set(false) }
    }

    /** A user retry must report its own result even if a scheduled copy also failed. */
    fun retryOut() {
        try {
            executor.execute { run(SaveSync.Direction.OUT, userRetry = true) }
        } catch (_: RejectedExecutionException) {
            // The session has already queued its final upload and shut down.
        }
    }

    /** Queue behind existing uploads before the emulation thread exits. A different
     * game can start immediately. The same game must wait before touching its files. */
    fun finish() {
        pending.schedule(storage.dir, executor) { run(SaveSync.Direction.OUT) }
        executor.shutdown()
    }

    private fun run(direction: SaveSync.Direction, userRetry: Boolean = false): Boolean {
        val result = runCatching {
            val root = SaveFolder.open(context) ?: return@runCatching null
            SaveLibrary.syncGame(storage, root, rootId, direction, romFileName)
        }.onFailure { Log.w(TAG, "sync failed", it) }.getOrNull()
        val previous = failed
        failed = result?.ok != true
        if (result == null) {
            if (userRetry || !previous) onUnavailable?.invoke()
            return false
        }
        if (!result.ok) {
            Log.w(TAG, "not synced: ${result.failed}")
            if (userRetry || !previous) onPartialFailure?.invoke(result.failed.size)
        } else if (userRetry || previous) onRecovered?.invoke()
        if (result.conflicts.isNotEmpty()) Log.i(TAG, "conflicts kept as copies: ${result.conflicts}")
        return result.ok
    }

    companion object {
        private const val TAG = "SaveMirror"
        private val pending = PendingSaveSync()

        internal fun awaitIdle(storage: GameStorage) {
            if (!pending.awaitIdle(storage.dir, 8000)) throw SaveSyncBusy()
        }

        /** A mirror for this game, or null when no save folder is set. */
        fun forGame(context: Context, storage: GameStorage, romFileName: String): SaveMirror? {
            val uri = SaveFolder.uri(context) ?: return null
            return SaveMirror(context.applicationContext, storage, uri.toString(), romFileName)
        }
    }
}

internal class SaveSyncBusy : Exception("Save folder still syncing")

/** Player launches are serialized. A timeout stops the launch, never the provider write. */
internal class PendingSaveSync {
    private val work = ConcurrentHashMap<File, CountDownLatch>()

    fun schedule(dir: File, executor: Executor, sync: () -> Unit) {
        val done = CountDownLatch(1)
        check(work.putIfAbsent(dir, done) == null) { "Overlapping save sync" }
        try {
            executor.execute {
                try {
                    sync()
                } finally {
                    work.remove(dir, done)
                    done.countDown()
                }
            }
        } catch (e: RejectedExecutionException) {
            work.remove(dir, done)
            done.countDown()
            throw e
        }
    }

    fun awaitIdle(dir: File, timeoutMs: Long): Boolean =
        work[dir]?.await(timeoutMs, TimeUnit.MILLISECONDS) ?: true
}
