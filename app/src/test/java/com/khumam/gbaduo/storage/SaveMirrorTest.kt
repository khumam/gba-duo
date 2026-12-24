package com.khumam.gbaduo.storage

import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import org.junit.Assert.*
import org.junit.Test

class SaveMirrorTest {
    @Test fun stalledUploadBlocksOnlyItsOwnGameUntilItActuallyFinishes() {
        val pending = PendingSaveSync()
        val game = File("a")
        val executor = Executors.newSingleThreadExecutor()
        val entered = CountDownLatch(1)
        val release = CountDownLatch(1)
        val events = mutableListOf<String>()
        executor.execute { events.add("queued") }
        pending.schedule(game, executor) {
            entered.countDown()
            release.await()
            events.add("final")
        }
        try {
            assertTrue(entered.await(5, TimeUnit.SECONDS))
            assertFalse(pending.awaitIdle(game, 20))
            assertTrue(pending.awaitIdle(File("b"), 20))
            assertThrows(IllegalStateException::class.java) { pending.schedule(game, executor) {} }
            assertFalse(pending.awaitIdle(game, 20))
        } finally {
            release.countDown()
            executor.shutdown()
        }
        assertTrue(pending.awaitIdle(game, 5000))
        assertTrue(executor.awaitTermination(5, TimeUnit.SECONDS))
        assertEquals(listOf("queued", "final"), events)
    }

    @Test fun failedSubmissionLeavesGameAvailable() {
        val pending = PendingSaveSync()
        val executor = Executors.newSingleThreadExecutor()
        executor.shutdown()
        val dir = File("a")
        assertThrows(java.util.concurrent.RejectedExecutionException::class.java) {
            pending.schedule(dir, executor) {}
        }
        assertTrue(pending.awaitIdle(dir, 0))
    }
}
