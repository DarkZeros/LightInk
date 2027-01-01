package com.lightink.companion

import org.junit.Assert.assertEquals
import org.junit.Test
import java.time.LocalDate

/** The rules of Ble::due() and Ble::nextSyncIn() in firmware/main/ble.cpp. */
class SyncTimingTest {
    private val day = 20_000L * 24 * 60 // A UTC midnight
    private fun at(h: Int, m: Int = 0) = day + h * 60 + m

    private fun watch(every: Int, last: Long, night: Int = 0, west: Int = 0, battery: Int = 800) = WatchState(
        token = 1,
        settings = listOf(
            Protocol.Setting(
                50, Protocol.Kind.ENUM, "Bluetooth", "Auto sync", 0, 4, listOf("Off", "5min", "15min", "1h", "6h"),
            ),
        ),
        values = mapOf(1 to west, 30 to night, 50 to every),
        lastSync = last * 60_000 + 700,
        batteryPermille = battery,
    )

    @Test
    fun hourlyOnesComeOnTheHour() {
        assertEquals(at(15), watch(3, at(14)).nextSync(at(14, 20)))
        assertEquals(at(16), watch(3, at(14)).nextSync(at(15))) // That one is going on or over
        // Sync now at 14:30: too soon at 15:00
        assertEquals(at(16), watch(3, at(14, 30)).nextSync(at(14, 31)))
        assertEquals(at(18), watch(4, at(12)).nextSync(at(12, 1)))
        assertEquals(at(19), watch(4, at(12, 30)).nextSync(at(12, 31)))
        // It found nothing new since: the same rhythm, also days later
        assertEquals(at(18), watch(4, at(12) - 3 * 24 * 60).nextSync(at(12, 1)))
        // The hour of a zone half an hour off
        assertEquals(at(14, 30), watch(3, at(13, 30), west = 330).nextSync(at(14)))
    }

    @Test
    fun shortOnesSkipTheNight() {
        assertEquals(at(14, 15), watch(2, at(14)).nextSync(at(14, 3)))
        assertEquals(at(14, 25), watch(1, at(14)).nextSync(at(14, 20)))
        assertEquals(at(3), watch(1, at(2), night = 1).nextSync(at(2, 10)))
        assertEquals(at(2, 15), watch(1, at(2)).nextSync(at(2, 10)))
        assertEquals(at(7, 5), watch(1, at(6), night = 1).nextSync(at(7)))
    }

    @Test
    fun noSyncOfItsOwn() {
        assertEquals(null, watch(0, at(14)).nextSync(at(14, 1)))
        assertEquals(null, watch(3, at(14), battery = 99).nextSync(at(14, 1)))
        assertEquals(null, WatchState(token = 1).nextSync(at(14)))
    }

    // Timers, so the phone's time zone doesn't matter
    private fun timer(start: Long, minutes: Int, on: Boolean = true) = Alarm(
        on, Alarm.Mode.TIMER, 1, true, Alarm.Ring.MIN1, minutes / 60, minutes % 60, 0, LocalDate.of(2026, 1, 1), start,
    )

    @Test
    fun warnsOfLateAlarms() {
        val now = at(14, 20)
        val watch = watch(3, at(14))
        // In time
        assertEquals(null, watch.alarmWarning(70, timer(now, 41), now))
        // In the minute of the sync the watch has already looked at its alarms
        assertEquals(AlarmWarning(at(15), null, at(15)), watch.alarmWarning(70, timer(now, 40), now))
        // Switched off too late, moved later, and back to what the watch has
        val known = watch.copy(alarms = mapOf(70 to timer(now, 10)))
        assertEquals(AlarmWarning(at(15), at(14, 30), null), known.alarmWarning(70, timer(now, 10, false), now))
        assertEquals(AlarmWarning(at(15), at(14, 30), null), known.alarmWarning(70, timer(now, 90), now))
        assertEquals(AlarmWarning(at(15), at(14, 30), at(14, 40)), known.alarmWarning(70, timer(now, 20), now))
        assertEquals(null, known.alarmWarning(70, timer(now, 10), now))
        // Never syncs: any change that matters
        val off = watch(0, at(14))
        assertEquals(AlarmWarning(null, null, now + 600), off.alarmWarning(70, timer(now, 600), now))
        assertEquals(null, off.alarmWarning(70, timer(now, 600, false), now))
    }
}
