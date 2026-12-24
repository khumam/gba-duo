package com.khumam.gbaduo.emu

import org.junit.Assert.*
import org.junit.Test

class StateRequestsTest {
    @Test fun rapidSaveAndLoadRequestsFinishOnceInOrderEvenIfOneFails() {
        val queue = StateRequests()
        val events = mutableListOf<String>()
        for (index in 1..4) queue.submit("slot$index", index % 2 == 1) { events += "done$index:$it" }
        queue.close()
        while (queue.service { path, save ->
            events += "$path:$save"
            if (path == "slot2") error("failed read")
            true
        }) Unit
        queue.cancelRemaining()
        queue.submit("late", true) { events += "late:$it" }
        assertEquals(listOf("slot1:true", "done1:true", "slot2:false", "done2:false",
            "slot3:true", "done3:true", "slot4:false", "done4:true", "late:false"), events)
    }

    @Test fun closingBeforeCoreLoadsAndOverflowReportEachFailure() {
        val queue = StateRequests()
        val rejected = mutableListOf<Int>()
        repeat(40) { i -> queue.submit("slot", true) { if (!it) rejected.add(i) } }
        assertEquals(8, rejected.size)
        queue.cancelRemaining()
        assertEquals((0..39).toList(), rejected.sorted())
    }
}
