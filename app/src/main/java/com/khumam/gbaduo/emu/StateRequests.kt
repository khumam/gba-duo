package com.khumam.gbaduo.emu

/** One consumer (the emulator), FIFO even across pause/quit. Never overwrite an accepted request. */
internal class StateRequests {
    private class Request(val path: String, val save: Boolean, val done: (Boolean) -> Unit)
    private val queue = ArrayDeque<Request>()
    private var closed = false

    fun submit(path: String, save: Boolean, done: (Boolean) -> Unit) {
        synchronized(queue) {
            if (!closed && queue.size < 32) {
                queue.addLast(Request(path, save, done))
                return
            }
        }
        done(false)
    }

    fun service(perform: (String, Boolean) -> Boolean): Boolean {
        val request = synchronized(queue) { queue.removeFirstOrNull() } ?: return false
        val ok = try { perform(request.path, request.save) } catch (_: Exception) { false }
        request.done(ok)
        return true
    }

    fun close() {
        synchronized(queue) { closed = true }
    }

    fun cancelRemaining() {
        close()
        while (service { _, _ -> false }) Unit
    }
}
